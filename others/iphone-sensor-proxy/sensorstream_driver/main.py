"""
SensorStream Driver — 主入口点 (Main entry point).

可通过以下方式运行 (Run via):
    python -m sensorstream_driver           # 推荐 (Recommended)
    python -m sensorstream_driver.main      # 也行 (Also works)
    python main.py                          # 直接运行 (Direct run)

选项 (Options):
    --wifi-port PORT    WiFi TCP 端口 (默认: 5678)
    --verbose, -v       详细日志输出

示例 (Examples):
    python -m sensorstream_driver --wifi-port 9000
"""

from __future__ import annotations

import argparse
import logging
import mimetypes
import os
import signal
import sys
import threading
import urllib.parse
from dataclasses import dataclass, field
from http.server import HTTPServer, BaseHTTPRequestHandler
from typing import Optional

# ---- 兼容直接运行 python main.py ----
if __name__ == "__main__" and __package__ is None:
    import sys as _sys
    from pathlib import Path
    _script_dir = Path(__file__).resolve().parent
    # 支持两种布局:
    #   1) main.py 在项目根目录 (如 /mnt/Car/main.py)
    #   2) main.py 在 sensorstream_driver/ 包内
    _sys.path.insert(0, str(_script_dir))          # 项目根目录
    _sys.path.insert(0, str(_script_dir.parent))    # sensorstream_driver/ 的父目录
    __package__ = "sensorstream_driver"

from .api import SensorDataStore, start_api_server  # noqa: E402
from .banner import print_banner                     # noqa: E402
from .transport import (                              # noqa: E402
    CameraFrame,
    DepthFrame,
    MessageCallbacks,
    start_wifi_server,
)
from .proto import (                                  # noqa: E402
    IMUData,
    NavSatFix,
    PointCloud2,
)
from .udp_forwarder import UdpForwarder

logger = logging.getLogger("sensorstream")


# ---------------------------------------------------------------------------
#  LatestQueue  (single-slot, keep-latest semantics)
# ---------------------------------------------------------------------------

@dataclass
class _Item:
    value: any = None
    available: bool = False


class LatestQueue:
    """A thread-safe single-slot queue that keeps only the latest value."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._cond = threading.Condition(self._lock)
        self._item: any = None
        self._available = False

    def put(self, item: any) -> None:
        with self._lock:
            self._item = item
            self._available = True
            self._cond.notify_all()

    def get(self, stop_event: threading.Event, timeout: float = 0.1) -> Optional[any]:
        with self._lock:
            while not self._available and not stop_event.is_set():
                self._cond.wait(timeout=timeout)
            if not self._available:
                return None
            item = self._item
            self._item = None
            self._available = False
            return item


# ---------------------------------------------------------------------------
#  Nanosecond timestamp → something human-readable
# ---------------------------------------------------------------------------

def _ns_to_sec(ns: int) -> float:
    return ns / 1_000_000_000.0


# ---------------------------------------------------------------------------
#  Worker loops (one per sensor type)
# ---------------------------------------------------------------------------

def _camera_worker(
    queue: LatestQueue,
    stop_event: threading.Event,
    publisher: Optional[any],
) -> None:
    """Pop camera frames and forward them."""
    while not stop_event.is_set():
        item: Optional[CameraFrame] = queue.get(stop_event)
        if item is None or item.timestamp_ns == 0:
            continue
        if publisher:
            publisher(item)
        else:
            logger.info(
                "Camera: %d bytes, timestamp=%.3f",
                len(item.jpeg_data),
                _ns_to_sec(item.timestamp_ns),
            )


def _depth_worker(
    queue: LatestQueue,
    stop_event: threading.Event,
    publisher: Optional[any],
) -> None:
    """Pop depth frames and forward them."""
    while not stop_event.is_set():
        item: Optional[DepthFrame] = queue.get(stop_event)
        if item is None or item.timestamp_ns == 0 or item.width == 0 or item.height == 0:
            continue
        if publisher:
            publisher(item)
        else:
            logger.info(
                "Depth: %dx%d, timestamp=%.3f",
                item.width, item.height, _ns_to_sec(item.timestamp_ns),
            )


def _imu_worker(
    queue: LatestQueue,
    stop_event: threading.Event,
    publisher: Optional[any],
) -> None:
    """Pop IMU data and forward them."""
    while not stop_event.is_set():
        item: Optional[IMUData] = queue.get(stop_event)
        if item is None or item.timestamp == 0:
            continue
        if publisher:
            publisher(item)
        else:
            logger.info(
                "IMU: accel=(%.2f,%.2f,%.2f) gyro=(%.2f,%.2f,%.2f), timestamp=%.3f",
                item.accel.x, item.accel.y, item.accel.z,
                item.gyro.x, item.gyro.y, item.gyro.z,
                _ns_to_sec(item.timestamp),
            )


def _gps_worker(
    queue: LatestQueue,
    stop_event: threading.Event,
    publisher: Optional[any],
) -> None:
    """Pop GPS fixes and forward them."""
    while not stop_event.is_set():
        item: Optional[NavSatFix] = queue.get(stop_event)
        if item is None or item.timestamp == 0:
            continue
        if publisher:
            publisher(item)
        else:
            logger.info(
                "GPS: lat=%.6f lon=%.6f alt=%.2f, timestamp=%.3f",
                item.latitude, item.longitude, item.altitude,
                _ns_to_sec(item.timestamp),
            )


def _pcl_worker(
    queue: LatestQueue,
    stop_event: threading.Event,
    publisher: Optional[any],
) -> None:
    """Pop point clouds and forward them."""
    while not stop_event.is_set():
        item: Optional[PointCloud2] = queue.get(stop_event)
        if item is None or item.timestamp == 0:
            continue
        if publisher:
            publisher(item)
        else:
            logger.info(
                "PointCloud: %dx%d, %d points, timestamp=%.3f",
                item.width, item.height,
                len(item.data) // (item.point_step or 1),
                _ns_to_sec(item.timestamp),
            )


# ---------------------------------------------------------------------------
#  Argument parsing
# ---------------------------------------------------------------------------

def _parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="SensorStream Driver — stream iPhone sensor data over WiFi.",
    )
    parser.add_argument(
        "--wifi-port", type=int, default=5678,
        help="TCP port for WiFi connections (default: 5678)",
    )
    parser.add_argument(
        "--verbose", "-v", action="store_true",
        help="Enable verbose (debug) logging",
    )
    parser.add_argument(
        "--api-port", type=int, default=0,
        help="Port for the REST API dashboard (0 = disabled, default: 0)",
    )
    parser.add_argument(
        "--udp-forward", action="store_true",
        help="Enable directed UDP forwarding of IMU+GPS (resolved once via mDNS)",
    )
    parser.add_argument(
        "--mdns-service", default="sensorstream._udp.local",
        help="mDNS service name to resolve for UDP target (default: sensorstream._udp.local)",
    )
    parser.add_argument(
        "--udp-port", type=int, default=0,
        help="Target UDP port; 0 = use port embedded in mDNS SRV record (default: 0)",
    )
    parser.add_argument(
        "--with-search", type=int, default=0, metavar="PORT",
        help="Enable one-time search HTTP server on PORT, serving /search endpoint",
    )
    parser.add_argument(
        "-r", "--search-dir", default="search",
        help="Directory to serve at /search endpoint (default: search)",
    )
    return parser.parse_args(argv)


# ---------------------------------------------------------------------------
#  Search HTTP server (one-time /search endpoint for ESP32)
# ---------------------------------------------------------------------------

def _start_search_server(args, udp_fwd, stop_event):
    """Start one-time search HTTP server for ESP32 /search access."""
    search_port = args.with_search
    search_dir = args.search_dir
    udp_port = args.udp_port if args.udp_port > 0 else 9999

    if not os.path.isdir(search_dir):
        logger.warning("Search directory '%s' not found, creating", search_dir)
        os.makedirs(search_dir, exist_ok=True)

    class SearchHandler(BaseHTTPRequestHandler):
        served = False
        lock = threading.Lock()

        def do_GET(self):
            parsed = urllib.parse.urlparse(self.path)
            if not parsed.path.startswith('/search'):
                self.send_error(404)
                return

            # One-time access: first request consumes the endpoint
            with SearchHandler.lock:
                if SearchHandler.served:
                    self.send_error(404, "Search endpoint expired")
                    return
                SearchHandler.served = True

            # Record visitor IP and set UDP target
            ip = self.client_address[0]
            logger.info("Search: visitor from %s, setting UDP target -> %s:%d",
                        ip, ip, udp_port)
            if udp_fwd is not None:
                udp_fwd.set_destination(ip, udp_port)

            # Determine file path relative to /search
            rel = parsed.path[len('/search'):].lstrip('/')
            base = search_dir

            if not rel:
                # Try default index files
                for idx in ('index.html', 'index.htm', 'index.json', 'index.txt'):
                    fp = os.path.join(base, idx)
                    if os.path.isfile(fp):
                        self._serve_file(fp)
                        return
                # Fallback: directory listing
                self._serve_dir(base)
            else:
                fp = os.path.join(base, rel)
                # Prevent directory traversal
                if not os.path.realpath(fp).startswith(os.path.realpath(base)):
                    self.send_error(403)
                    return
                if os.path.isfile(fp):
                    self._serve_file(fp)
                else:
                    self.send_error(404)

        def _serve_file(self, fp):
            ctype, _ = mimetypes.guess_type(fp)
            if ctype is None:
                ctype = 'application/octet-stream'
            try:
                with open(fp, 'rb') as f:
                    data = f.read()
                self.send_response(200)
                self.send_header('Content-Type', ctype)
                self.send_header('Content-Length', str(len(data)))
                self.end_headers()
                self.wfile.write(data)
            except OSError as e:
                self.send_error(500, str(e))

        def _serve_dir(self, base):
            try:
                files = os.listdir(base)
                html = '<html><body><h1>Search directory</h1><ul>'
                for f in sorted(files):
                    html += f'<li><a href="/search/{f}">{f}</a></li>'
                html += '</ul></body></html>'
                data = html.encode('utf-8')
                self.send_response(200)
                self.send_header('Content-Type', 'text/html; charset=utf-8')
                self.send_header('Content-Length', str(len(data)))
                self.end_headers()
                self.wfile.write(data)
            except OSError as e:
                self.send_error(500, str(e))

        def log_message(self, fmt, *args):
            logger.info("Search: %s - %s", self.client_address[0], fmt % args)

    server = HTTPServer(('0.0.0.0', search_port), SearchHandler)
    thread = threading.Thread(target=server.serve_forever,
                              name="search-server", daemon=True)
    thread.start()
    logger.info("Search server at http://0.0.0.0:%d/search (one-time access)",
                search_port)


# ---------------------------------------------------------------------------
#  Main
# ---------------------------------------------------------------------------

def main(argv: list[str] | None = None) -> int:
    args = _parse_args(argv)

    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S",
        stream=sys.stdout,
    )

    # -- Banner --
    print_banner(args.wifi_port)

    # -- Queues (one per sensor type) --
    camera_q = LatestQueue()
    depth_q = LatestQueue()
    imu_q = LatestQueue()
    gps_q = LatestQueue()
    pcl_q = LatestQueue()

    # -- 数据存储 (API 用) --
    data_store = SensorDataStore()

    # -- User-supplied publishers (optional, can be set after construction) --
    # These are callables that take the decoded data.  By default we just log.
    on_camera: Optional[any] = lambda f: data_store.update_camera(f)
    on_depth: Optional[any] = lambda f: data_store.update_depth(f)
    on_pcl: Optional[any] = lambda d: data_store.update_pointcloud(d)

    def _imu_cb(d: IMUData) -> None:
        data_store.update_imu(d)
        if udp_fwd is not None:
            udp_fwd.update_imu(d)

    def _gps_cb(d: NavSatFix) -> None:
        data_store.update_gps(d)
        if udp_fwd is not None:
            udp_fwd.update_gps(d)

    on_imu: Optional[any] = _imu_cb
    on_gps: Optional[any] = _gps_cb

    # -- Stop event --
    stop_event = threading.Event()

    # -- Optional UDP forwarder (IMU + GPS only) --
    udp_fwd: Optional[UdpForwarder] = None

    if args.with_search:
        # Search mode: destination set by HTTP visitor (no mDNS)
        fwd_port = args.udp_port if args.udp_port > 0 else 9999
        udp_fwd = UdpForwarder("", fwd_port)
    elif args.udp_forward:
        fwd_port = args.udp_port if args.udp_port > 0 else 9999
        udp_fwd = UdpForwarder(args.mdns_service, fwd_port)
        if not udp_fwd.start():
            logger.warning("UDP forwarder disabled (mDNS resolution failed)")
            udp_fwd = None

    # -- Worker threads --
    workers = [
        threading.Thread(target=_camera_worker, args=(camera_q, stop_event, lambda x: on_camera(x) if on_camera else None), daemon=True),
        threading.Thread(target=_depth_worker, args=(depth_q, stop_event, lambda x: on_depth(x) if on_depth else None), daemon=True),
        threading.Thread(target=_imu_worker, args=(imu_q, stop_event, lambda x: on_imu(x) if on_imu else None), daemon=True),
        threading.Thread(target=_gps_worker, args=(gps_q, stop_event, lambda x: on_gps(x) if on_gps else None), daemon=True),
        threading.Thread(target=_pcl_worker, args=(pcl_q, stop_event, lambda x: on_pcl(x) if on_pcl else None), daemon=True),
    ]
    for w in workers:
        w.start()

    # -- Transport callbacks --
    cb = MessageCallbacks(
        on_camera=lambda f: camera_q.put(f),
        on_depth=lambda f: depth_q.put(f),
        on_imu=lambda d: imu_q.put(d),
        on_gps=lambda d: gps_q.put(d),
        on_pointcloud=lambda d: pcl_q.put(d),
    )

    # -- Start WiFi server in background thread --
    transport_threads = [
        threading.Thread(
            target=start_wifi_server,
            args=(cb, args.wifi_port, stop_event),
            daemon=True,
        ),
    ]
    for t in transport_threads:
        t.start()

    # -- Start API server (if enabled) --
    if args.api_port:
        api_thread = threading.Thread(
            target=start_api_server,
            args=(data_store, args.api_port),
            daemon=True,
        )
        api_thread.start()
        logger.info("REST API dashboard at http://localhost:%d", args.api_port)

    # -- Start search HTTP server (one-time access) --
    if args.with_search:
        _start_search_server(args, udp_fwd, stop_event)

    logger.info("SensorStream Driver is running. Press Ctrl+C to stop.")

    # -- Handle graceful shutdown --
    def _signal_handler(signum, frame) -> None:  # noqa: ANN001
        logger.info("Shutting down…")
        stop_event.set()

    signal.signal(signal.SIGINT, _signal_handler)
    signal.signal(signal.SIGTERM, _signal_handler)

    # Wait here until stop is requested
    signal.pause()
    stop_event.set()

    # Wait for transport threads to finish
    for t in transport_threads:
        t.join(timeout=2.0)

    # -- 关闭 UDP forwarder --  <-- 插入开始
    if udp_fwd is not None:
        udp_fwd.stop()
    # -- 插入结束 -->

    logger.info("SensorStream Driver stopped.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
