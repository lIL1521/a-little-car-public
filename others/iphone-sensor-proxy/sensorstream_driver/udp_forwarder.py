"""
UDP forwarder for SensorStream driver.

Sends a minimal data stream (IMU + GPS only) over directed UDP.
The destination address is resolved **once** via mDNS (zeroconf if
available, otherwise a DNS getaddrinfo fallback) to avoid per-packet
mDNS traffic.

Wire format (little-endian, all values zero-filled when missing):

    offset  size  field
    0       8     imu_timestamp_ns   (uint64)
    8       4     accel.x            (float32)
    12      4     accel.y            (float32)
    16      4     accel.z            (float32)
    20      4     gyro.x             (float32)
    24      4     gyro.y             (float32)
    28      4     gyro.z             (float32)
    32      4     orientation.x      (float32)
    36      4     orientation.y      (float32)
    40      4     orientation.z      (float32)
    44      4     orientation.w      (float32)
    48      8     gps_timestamp_ns   (uint64)
    56      8     latitude           (float64)
    64      8     longitude          (float64)
    72      8     altitude           (float64)
    80      4     gps_status         (int32)
    total:  84 bytes
"""

from __future__ import annotations

import logging
import socket
import struct
import threading
from typing import Optional

from .proto import IMUData, NavSatFix

logger = logging.getLogger("sensorstream")

_PACKET_FORMAT = "<Qffffff ffff Qddd i"
_PACKET_SIZE = struct.calcsize(_PACKET_FORMAT)  # 84


class UdpForwarder:
    """Forward IMU+GPS packets to a host resolved once via mDNS.

    Parameters
    ----------
    mdns_service : str
        Service name to resolve, e.g. ``"sensorstream._udp.local"``.
    port : int
        UDP destination port.
    """

    def __init__(self, mdns_service: str, port: int) -> None:
        self._mdns_service = mdns_service
        self._port = port
        self._sock: Optional[socket.socket] = None
        self._dest: Optional[tuple[str, int]] = None
        self._lock = threading.Lock()
        self._latest_imu: Optional[IMUData] = None
        self._latest_gps: Optional[NavSatFix] = None
        self._failed = False

    # -- mDNS resolution (called once) --
    def _resolve_once(self) -> Optional[tuple[str, int]]:
        # 1) Try zeroconf (optional dependency)
        try:
            from zeroconf import Zeroconf, ServiceListener  # type: ignore
            import time

            class _Listener(ServiceListener):
                def __init__(self) -> None:
                    self.addr: Optional[str] = None
                    self.done = threading.Event()

                def add_service(self, zc, type_, name) -> None:  # noqa: ANN001
                    self._update(zc, type_, name)

                def update_service(self, zc, type_, name) -> None:  # noqa: ANN001
                    self._update(zc, type_, name)

                def remove_service(self, zc, type_, name) -> None:  # noqa: ANN001
                    pass

                def _update(self, zc, type_, name) -> None:  # noqa: ANN001
                    try:
                        info = zc.get_service_info(type_, name, timeout=2000)
                        if info and info.addresses:
                            import socket as _s
                            self.addr = _s.inet_ntoa(info.addresses[0])
                            self.done.set()
                    except Exception as exc:  # noqa: BLE001
                        logger.debug("mDNS zeroconf info error: %s", exc)

            zc = None
            try:
                zc = Zeroconf()
                listener = _Listener()
                # Accept either "name._tcp.local." or bare service name
                stype = self._mdns_service
                if not stype.endswith("."):
                    stype += "."
                zc.add_service_listener(stype, listener)
                # Resolve exactly once, bounded wait
                if listener.done.wait(timeout=2.0) and listener.addr:
                    logger.info(
                        "UDP forwarder: mDNS resolved %s -> %s:%d",
                        self._mdns_service, listener.addr, self._port,
                    )
                    return listener.addr, self._port
                logger.warning(
                    "UDP forwarder: mDNS resolution timed out for %s, "
                    "falling back to getaddrinfo",
                    self._mdns_service,
                )
            finally:
                if zc is not None:
                    try:
                        zc.close()
                    except Exception:  # noqa: BLE001
                        pass
        except ImportError:
            logger.debug("zeroconf not installed; using getaddrinfo fallback")
        except Exception as exc:  # noqa: BLE001
            logger.warning("UDP forwarder: mDNS resolution error: %s", exc)

        # 2) Fallback: ordinary DNS lookup of the service name (minus suffix)
        candidate = self._mdns_service
        for suffix in ("._udp.local", "._tcp.local", ".local", "._udp", "._tcp"):
            if candidate.endswith(suffix):
                candidate = candidate[: -len(suffix)]
                break
        try:
            infos = socket.getaddrinfo(candidate, self._port, socket.AF_INET,
                                       socket.SOCK_DGRAM)
            if infos:
                addr = infos[0][4][0]
                logger.info(
                    "UDP forwarder: getaddrinfo resolved %s -> %s:%d",
                    candidate, addr, self._port,
                )
                return addr, self._port
        except OSError as exc:
            logger.error("UDP forwarder: failed to resolve %s: %s",
                         candidate, exc)
        return None

    # -- Public API --
    def start(self) -> bool:
        dest = self._resolve_once()
        if dest is None:
            self._failed = True
            return False
        self._dest = dest
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        logger.info("UDP forwarder ready -> %s:%d (packet=%d bytes)",
                    dest[0], dest[1], _PACKET_SIZE)
        return True

    def set_destination(self, host: str, port: int) -> None:
        """Set destination directly (bypass mDNS). Used by search server."""
        with self._lock:
            self._dest = (host, port)
            if self._sock is None:
                self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._failed = False
        logger.info("UDP forwarder: destination set to %s:%d (packet=%d bytes)",
                    host, port, _PACKET_SIZE)

    @property
    def failed(self) -> bool:
        return self._failed

    def _build_packet(self) -> bytes:
        imu = self._latest_imu
        gps = self._latest_gps

        # IMU fields (zero when None)
        if imu is None or imu.timestamp == 0:
            i_ts = 0
            ax = ay = az = 0.0
            gx = gy = gz = 0.0
            qx = qy = qz = qw = 0.0
        else:
            i_ts = imu.timestamp
            ax, ay, az = imu.accel.x, imu.accel.y, imu.accel.z
            gx, gy, gz = imu.gyro.x, imu.gyro.y, imu.gyro.z
            qx, qy, qz, qw = (imu.orientation.x, imu.orientation.y,
                              imu.orientation.z, imu.orientation.w)

        # GPS fields (zero when None)
        if gps is None or gps.timestamp == 0:
            g_ts = 0
            lat = lon = alt = 0.0
            status = 0
        else:
            g_ts = gps.timestamp
            lat, lon, alt = gps.latitude, gps.longitude, gps.altitude
            status = gps.status.status

        return struct.pack(
            _PACKET_FORMAT,
            i_ts,
            ax, ay, az,
            gx, gy, gz,
            qx, qy, qz, qw,
            g_ts,
            lat, lon, alt,
            status,
        )

    def update_imu(self, imu: IMUData) -> None:
        if self._failed or self._sock is None or self._dest is None:
            return
        with self._lock:
            self._latest_imu = imu
            packet = self._build_packet()
        try:
            self._sock.sendto(packet, self._dest)
        except OSError as exc:
            logger.debug("UDP sendto (imu) failed: %s", exc)

    def update_gps(self, gps: NavSatFix) -> None:
        if self._failed or self._sock is None or self._dest is None:
            return
        with self._lock:
            self._latest_gps = gps
            packet = self._build_packet()
        try:
            self._sock.sendto(packet, self._dest)
        except OSError as exc:
            logger.debug("UDP sendto (gps) failed: %s", exc)

    def stop(self) -> None:
        if self._sock is not None:
            try:
                self._sock.close()
            except OSError:
                pass
            self._sock = None
