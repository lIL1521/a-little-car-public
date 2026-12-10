"""
Network transport layer for SensorStream driver.

Implements one transport:
  - **WiFi server**: TCP server that accepts iPhone connections, receives
    chunked protobuf messages (13-byte header + payload).
"""

from __future__ import annotations

import errno
import logging
import select
import socket
import struct
import threading
from dataclasses import dataclass, field
from typing import Callable, List, Optional

from .proto import (
    CameraData,
    DepthImage,
    IMUData,
    NavSatFix,
    PointCloud2,
    SensorMessage,
)

logger = logging.getLogger("sensorstream")

# ---------------------------------------------------------------------------
#  Types
# ---------------------------------------------------------------------------

# Raw "frame" produced by the transport layer and consumed by the app
@dataclass
class CameraFrame:
    jpeg_data: bytes = b""
    timestamp_ns: int = 0


@dataclass
class DepthFrame:
    depth_data: bytes = b""  # raw uint16 bytes, row-major
    width: int = 0
    height: int = 0
    timestamp_ns: int = 0
    frame_id: str = ""


# Callback signatures
OnCamera = Callable[[CameraFrame], None]
OnDepth = Callable[[DepthFrame], None]
OnImu = Callable[[IMUData], None]
OnGps = Callable[[NavSatFix], None]
OnPointCloud = Callable[[PointCloud2], None]


@dataclass
class MessageCallbacks:
    on_camera: Optional[OnCamera] = None
    on_depth: Optional[OnDepth] = None
    on_imu: Optional[OnImu] = None
    on_gps: Optional[OnGps] = None
    on_pointcloud: Optional[OnPointCloud] = None


# ---------------------------------------------------------------------------
#  WiFi chunked protocol constants
# ---------------------------------------------------------------------------

WIFI_HEADER_SIZE = 13  # [msg_id:4][seq:4][is_last:1][data_size:4]


def _read_be32(buf: bytes, off: int = 0) -> int:
    return (buf[off] << 24) | (buf[off + 1] << 16) | (buf[off + 2] << 8) | buf[off + 3]


# ---------------------------------------------------------------------------
#  ChunkReceiver  (reassembles chunked WiFi messages)
# ---------------------------------------------------------------------------

class ChunkReceiver:
    """Collects chunks for a single ``message_id`` and reassembles them."""

    def __init__(self, message_id: int) -> None:
        self._message_id = message_id
        self._chunks: dict[int, bytes] = {}
        self._last_received = False

    def add_chunk(self, sequence: int, data: bytes, is_last: bool) -> None:
        if sequence in self._chunks:
            logger.warning("Duplicate chunk %d for msg %d, ignoring", sequence, self._message_id)
            return
        self._chunks[sequence] = data
        if is_last:
            self._last_received = True

    def is_complete(self) -> bool:
        if not self._last_received or not self._chunks:
            return False
        max_seq = max(self._chunks)
        return all(i in self._chunks for i in range(max_seq + 1))

    def reconstruct(self) -> bytes:
        max_seq = max(self._chunks)
        parts = [self._chunks[i] for i in range(max_seq + 1)]
        return b"".join(parts)


# ---------------------------------------------------------------------------
#  Protobuf dispatch
# ---------------------------------------------------------------------------

def _dispatch_protobuf(payload: bytes, cb: MessageCallbacks, transport: str) -> None:
    """Parse a ``SensorMessage`` from *payload* and invoke the matching callback."""
    try:
        msg = SensorMessage.from_bytes(payload)
    except Exception as exc:
        logger.error("%s: failed to parse protobuf: %s", transport, exc)
        return

    if msg.camera is not None and cb.on_camera:
        frame = CameraFrame(
            jpeg_data=msg.camera.image_data,
            timestamp_ns=msg.camera.timestamp,
        )
        cb.on_camera(frame)
        logger.debug("%s: camera frame dispatched (%d bytes)", transport, len(frame.jpeg_data))

    elif msg.imu is not None and cb.on_imu:
        cb.on_imu(msg.imu)
        logger.debug("%s: IMU data dispatched", transport)

    elif msg.depth is not None and cb.on_depth:
        frame = DepthFrame(
            depth_data=msg.depth.depth_data,
            width=msg.depth.width,
            height=msg.depth.height,
            timestamp_ns=msg.depth.timestamp,
            frame_id=msg.depth.frame_id,
        )
        cb.on_depth(frame)
        logger.debug("%s: depth frame dispatched", transport)

    elif msg.gps is not None and cb.on_gps:
        cb.on_gps(msg.gps)
        logger.debug("%s: GPS fix dispatched", transport)

    elif msg.pointcloud is not None and cb.on_pointcloud:
        cb.on_pointcloud(msg.pointcloud)
        logger.debug("%s: pointcloud dispatched", transport)

    else:
        logger.warning("%s: unknown or empty protobuf message", transport)


# ---------------------------------------------------------------------------
#  WiFi server
# ---------------------------------------------------------------------------

def _set_recv_timeout(sock: socket.socket, timeout_ms: int) -> None:
    sock.settimeout(timeout_ms / 1000.0)


def _handle_wifi_connection(
    client_sock: socket.socket,
    client_addr: tuple,
    cb: MessageCallbacks,
    stop_event: threading.Event,
) -> None:
    """Handle one WiFi client connection (called from a dedicated thread)."""
    addr_str = f"{client_addr[0]}:{client_addr[1]}"
    logger.info("WiFi connection established with %s", addr_str)
    _set_recv_timeout(client_sock, 200)

    buf = bytearray()
    receivers: dict[int, ChunkReceiver] = {}

    while not stop_event.is_set():
        try:
            data = client_sock.recv(65536)
        except socket.timeout:
            continue
        except OSError as e:
            if e.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                continue
            logger.error("WiFi: recv error from %s: %s", addr_str, e)
            break
        if not data:
            logger.info("WiFi connection closed by %s", addr_str)
            break

        buf.extend(data)

        while True:
            if len(buf) < WIFI_HEADER_SIZE:
                break

            message_id = _read_be32(buf, 0)
            sequence = _read_be32(buf, 4)
            is_last = buf[8] != 0
            data_size = _read_be32(buf, 9)

            if len(buf) < WIFI_HEADER_SIZE + data_size:
                break

            chunk = bytes(buf[WIFI_HEADER_SIZE:WIFI_HEADER_SIZE + data_size])
            del buf[:WIFI_HEADER_SIZE + data_size]

            # Manage receivers
            if message_id not in receivers:
                receivers[message_id] = ChunkReceiver(message_id)
            elif sequence == 0:
                # Sequence 0 starts a new message — evict stale incomplete entry
                logger.warning("WiFi: evicting stale receiver for msg_id=%d", message_id)
                receivers[message_id] = ChunkReceiver(message_id)

            receivers[message_id].add_chunk(sequence, chunk, is_last)

            if receivers[message_id].is_complete():
                complete = receivers[message_id].reconstruct()
                del receivers[message_id]
                _dispatch_protobuf(complete, cb, "WiFi")

    client_sock.close()


def start_wifi_server(
    callbacks: MessageCallbacks,
    port: int,
    stop_event: threading.Event,
) -> None:
    """Start a TCP server on *port*.  Spawns one thread per client.

    Blocks until *stop_event* is set.  Call from a dedicated thread.
    """
    server_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server_sock.settimeout(0.2)  # so accept() wakes up to check stop_event
    server_sock.bind(("0.0.0.0", port))
    server_sock.listen(5)
    logger.info("WiFi server listening on 0.0.0.0:%d", port)

    while not stop_event.is_set():
        try:
            client_sock, client_addr = server_sock.accept()
        except socket.timeout:
            continue
        except OSError:
            if not stop_event.is_set():
                logger.exception("WiFi: accept failed")
            continue

        t = threading.Thread(
            target=_handle_wifi_connection,
            args=(client_sock, client_addr, callbacks, stop_event),
            daemon=True,
        )
        t.start()

    server_sock.close()
