"""
SensorStream REST API — 通过 HTTP 查看实时传感器数据。

提供 Flask Web 服务器，支持：
  - JSON API 端点查看 IMU、GPS、深度、点云数据
  - 直接查看相机 JPEG 帧
  - 浏览器 Web 仪表盘（自动刷新）

用法 (Usage):
    from sensorstream_driver.api import SensorDataStore, start_api_server

    store = SensorDataStore()
    # 将 worker 的 publisher 指向 store.update_xxx()
    start_api_server(store, port=8080)
"""

from __future__ import annotations

import io
import json
import logging
import threading
import time
from dataclasses import dataclass, field, asdict
from typing import Optional

from .proto import IMUData, NavSatFix, PointCloud2
from .transport import CameraFrame, DepthFrame

logger = logging.getLogger("sensorstream.api")

# ---------------------------------------------------------------------------
#  Thread-safe sensor data store (保持最新一份数据)
# ---------------------------------------------------------------------------

@dataclass
class _StoreItem:
    data: any = None
    timestamp: float = 0.0
    available: bool = False


class SensorDataStore:
    """Thread-safe store that keeps the latest data from each sensor type.

    Supports streaming via threading.Condition for MJPEG and SSE.
    """

    def __init__(self, max_camera_frames: int = 5) -> None:
        self._lock = threading.Lock()
        self.camera: list[CameraFrame] = []  # 保留最近 N 帧
        self._max_camera = max_camera_frames
        self.depth: _StoreItem = _StoreItem()
        self.imu: _StoreItem = _StoreItem()
        self.gps: _StoreItem = _StoreItem()
        self.pointcloud: _StoreItem = _StoreItem()

        # -- 流式传输条件变量 --
        self._camera_cond = threading.Condition(self._lock)
        self._sse_cond = threading.Condition(self._lock)
        self._sse_counter: int = 0

    # -- 更新方法 (给 worker 线程调用) --

    def update_camera(self, frame: CameraFrame) -> None:
        with self._lock:
            self.camera.append(frame)
            if len(self.camera) > self._max_camera:
                self.camera.pop(0)
            self._camera_cond.notify_all()

    def update_depth(self, frame: DepthFrame) -> None:
        with self._lock:
            self.depth.data = frame
            self.depth.timestamp = time.time()
            self.depth.available = True
            self._sse_counter += 1
            self._sse_cond.notify_all()

    def update_imu(self, data: IMUData) -> None:
        with self._lock:
            self.imu.data = data
            self.imu.timestamp = time.time()
            self.imu.available = True
            self._sse_counter += 1
            self._sse_cond.notify_all()

    def update_gps(self, data: NavSatFix) -> None:
        with self._lock:
            self.gps.data = data
            self.gps.timestamp = time.time()
            self.gps.available = True
            self._sse_counter += 1
            self._sse_cond.notify_all()

    def update_pointcloud(self, data: PointCloud2) -> None:
        with self._lock:
            self.pointcloud.data = data
            self.pointcloud.timestamp = time.time()
            self.pointcloud.available = True
            self._sse_counter += 1
            self._sse_cond.notify_all()

    # -- 读取方法 (给 API 调用) --

    def get_latest_camera(self) -> Optional[CameraFrame]:
        with self._lock:
            return self.camera[-1] if self.camera else None

    def get_camera_count(self) -> int:
        with self._lock:
            return len(self.camera)

    def get_latest_depth(self) -> Optional[DepthFrame]:
        with self._lock:
            return self.depth.data if self.depth.available else None

    def get_latest_imu(self) -> Optional[IMUData]:
        with self._lock:
            return self.imu.data if self.imu.available else None

    def get_latest_gps(self) -> Optional[NavSatFix]:
        with self._lock:
            return self.gps.data if self.gps.available else None

    def get_latest_pointcloud(self) -> Optional[PointCloud2]:
        with self._lock:
            return self.pointcloud.data if self.pointcloud.available else None

    # -- 流式传输：等待新数据 --

    def wait_for_camera(self, last_count: int, timeout: float = 1.0) -> Optional[int]:
        """阻塞直到有新相机帧到达。返回当前帧数，超时返回 None。"""
        with self._camera_cond:
            while len(self.camera) == last_count:
                if not self._camera_cond.wait(timeout=timeout):
                    return None  # 超时
            return len(self.camera)

    def wait_for_sse_data(self, last_counter: int, timeout: float = 1.0) -> Optional[int]:
        """阻塞直到有新 SSE 数据到达。返回当前计数器值，超时返回 None。"""
        with self._sse_cond:
            while self._sse_counter == last_counter:
                if not self._sse_cond.wait(timeout=timeout):
                    return None  # 超时
            return self._sse_counter

    def get_summary(self) -> dict:
        """返回所有传感器最新数据的 JSON 摘要。"""
        with self._lock:
            info: dict[str, any] = {
                "camera": None,
                "depth": None,
                "imu": None,
                "gps": None,
                "pointcloud": None,
                "timestamp": time.time(),
            }

            if self.camera:
                f = self.camera[-1]
                info["camera"] = {
                    "size_bytes": len(f.jpeg_data),
                    "timestamp_ns": f.timestamp_ns,
                    "frames_buffered": len(self.camera),
                }

            if self.depth.available and self.depth.data:
                d = self.depth.data
                info["depth"] = {
                    "width": d.width,
                    "height": d.height,
                    "size_bytes": len(d.depth_data),
                    "timestamp_ns": d.timestamp_ns,
                    "frame_id": d.frame_id,
                    "updated_at": self.depth.timestamp,
                }

            if self.imu.available and self.imu.data:
                imu = self.imu.data
                ns = imu.timestamp / 1_000_000_000.0
                info["imu"] = {
                    "timestamp_sec": round(ns, 3),
                    "accel": {"x": imu.accel.x, "y": imu.accel.y, "z": imu.accel.z},
                    "gyro": {"x": imu.gyro.x, "y": imu.gyro.y, "z": imu.gyro.z},
                    "orientation": {
                        "x": imu.orientation.x,
                        "y": imu.orientation.y,
                        "z": imu.orientation.z,
                        "w": imu.orientation.w,
                    },
                    "frame_id": imu.frame_id,
                    "updated_at": self.imu.timestamp,
                }

            if self.gps.available and self.gps.data:
                gps = self.gps.data
                ns = gps.timestamp / 1_000_000_000.0
                info["gps"] = {
                    "timestamp_sec": round(ns, 3),
                    "latitude": gps.latitude,
                    "longitude": gps.longitude,
                    "altitude": gps.altitude,
                    "status": gps.status.status,
                    "frame_id": gps.frame_id,
                    "updated_at": self.gps.timestamp,
                }

            if self.pointcloud.available and self.pointcloud.data:
                pcl = self.pointcloud.data
                ns = pcl.timestamp / 1_000_000_000.0
                n_points = len(pcl.data) // (pcl.point_step or 1) if pcl.data else 0
                info["pointcloud"] = {
                    "timestamp_sec": round(ns, 3),
                    "width": pcl.width,
                    "height": pcl.height,
                    "num_points": n_points,
                    "point_step": pcl.point_step,
                    "size_bytes": len(pcl.data),
                    "frame_id": pcl.frame_id,
                    "updated_at": self.pointcloud.timestamp,
                }

            return info


# ---------------------------------------------------------------------------
#  Flask API
# ---------------------------------------------------------------------------

_HTML_DASHBOARD = r"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>SensorStream 仪表盘 (流式)</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body { font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
         background: #0f172a; color: #e2e8f0; padding: 20px; }
  h1 { font-size: 1.8rem; margin-bottom: 20px; color: #38bdf8; display: flex; align-items: center; gap: 10px; }
  h1 small { font-size: 0.9rem; color: #94a3b8; font-weight: normal; }
  .stream-badge { font-size: 0.7rem; background: #1e40af; color: #93c5fd; padding: 2px 10px; border-radius: 8px; margin-left: 8px; }
  .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(340px, 1fr)); gap: 16px; }
  .card { background: #1e293b; border-radius: 12px; padding: 16px; box-shadow: 0 4px 12px rgba(0,0,0,0.3); }
  .card h2 { font-size: 1.1rem; color: #facc15; margin-bottom: 10px; display: flex; align-items: center; gap: 8px; }
  .card .badge { font-size: 0.7rem; background: #334155; padding: 2px 8px; border-radius: 8px; color: #94a3b8; }
  .card table { width: 100%; font-size: 0.9rem; }
  .card td { padding: 3px 6px; }
  .card td:first-child { color: #94a3b8; }
  .card td:last-child { font-family: 'SF Mono', 'Cascadia Code', monospace; text-align: right; }
  .camera-img { max-width: 100%; border-radius: 8px; margin-top: 8px; display: block; }
  .status-dot { display: inline-block; width: 10px; height: 10px; border-radius: 50%; margin-right: 6px; }
  .dot-on { background: #22c55e; box-shadow: 0 0 6px #22c55e; }
  .dot-off { background: #ef4444; }
  .fps { color: #94a3b8; font-size: 0.75rem; }
  .footer { margin-top: 20px; text-align: center; color: #475569; font-size: 0.8rem; }
  .nav { display: flex; gap: 10px; margin-bottom: 16px; flex-wrap: wrap; }
  .nav a { color: #38bdf8; text-decoration: none; padding: 6px 14px; border: 1px solid #334155;
           border-radius: 8px; font-size: 0.85rem; transition: all 0.2s; }
  .nav a:hover { background: #334155; border-color: #38bdf8; }
  .nav a.api-link { color: #a78bfa; border-color: #4c1d95; }
  .nav a.api-link:hover { background: #2e1065; border-color: #a78bfa; }
  .nav a.stream-link { color: #22c55e; border-color: #166534; }
  .nav a.stream-link:hover { background: #052e16; border-color: #22c55e; }
  @media (prefers-color-scheme: light) {
    body { background: #f8fafc; color: #1e293b; }
    .card { background: #ffffff; box-shadow: 0 2px 8px rgba(0,0,0,0.1); }
    h1 { color: #0284c7; }
    .card h2 { color: #ca8a04; }
    .nav a { border-color: #cbd5e1; }
  }
</style>
</head>
<body>
<h1>📡 SensorStream <small>实时传感器数据 <span class="stream-badge">🔴 流式</span></small></h1>
<div class="nav">
  <a href="/" class="active">📊 仪表盘</a>
  <a href="/api/camera/stream.mjpg" class="stream-link" target="_blank">🎥 MJPEG 流</a>
  <a href="/api/stream" class="stream-link" target="_blank">⚡ SSE 流</a>
  <a href="/api/all" class="api-link" target="_blank">📡 API (JSON)</a>
</div>
<div class="grid" id="root">连接 SSE 流中…</div>
<div class="footer" id="footer">SensorStream Driver · MJPEG + SSE 流式传输</div>

<script>
(function() {
  const root = document.getElementById('root');

  // ---- SSE: 所有传感器数据 ----
  const evtSource = new EventSource('/api/stream');
  evtSource.onmessage = function(e) {
    try {
      const d = JSON.parse(e.data);
      renderDashboard(d);
    } catch (err) {
      console.error('SSE parse error', err);
    }
  };
  evtSource.onerror = function() {
    root.innerHTML = '<p style="color:#ef4444">❌ SSE 连接断开，正在重连…</p>';
  };

  function renderDashboard(d) {
    let html = '';

    // --- Camera (MJPEG <img>) ---
    html += '<div class="card"><h2>📷 相机 <span class="badge" id="cam-badge">';
    if (d.camera) {
      html += (d.camera.frames_buffered || 0) + ' 帧';
    } else {
      html += '等待中…';
    }
    html += '</span></h2>';
    if (d.camera) {
      html += '<img class="camera-img" src="/api/camera/stream.mjpg" alt="Camera MJPEG stream">';
    } else {
      html += '<p style="color:#94a3b8">⏳ 等待相机数据…</p>';
    }
    html += '</div>';

    // --- IMU ---
    html += '<div class="card"><h2>🔄 IMU</h2>';
    if (d.imu) {
      html += '<table>';
      html += '<tr><td>⏱ 时间</td><td>' + d.imu.timestamp_sec + ' s</td></tr>';
      html += '<tr><td>📐 加速度</td><td>' + d.imu.accel.x.toFixed(3) + ', ' + d.imu.accel.y.toFixed(3) + ', ' + d.imu.accel.z.toFixed(3) + '</td></tr>';
      html += '<tr><td>🔄 角速度</td><td>' + d.imu.gyro.x.toFixed(3) + ', ' + d.imu.gyro.y.toFixed(3) + ', ' + d.imu.gyro.z.toFixed(3) + '</td></tr>';
      html += '<tr><td>🧭 朝向</td><td>w=' + d.imu.orientation.w.toFixed(3) + '</td></tr>';
      html += '<tr><td>🔖 Frame ID</td><td>' + (d.imu.frame_id || '—') + '</td></tr>';
      html += '</table>';
    } else {
      html += '<p style="color:#94a3b8">⏳ 等待 IMU 数据…</p>';
    }
    html += '</div>';

    // --- GPS ---
    html += '<div class="card"><h2>🌍 GPS</h2>';
    if (d.gps) {
      html += '<table>';
      html += '<tr><td>⏱ 时间</td><td>' + d.gps.timestamp_sec + ' s</td></tr>';
      html += '<tr><td>📍 纬度</td><td>' + d.gps.latitude.toFixed(6) + '°</td></tr>';
      html += '<tr><td>📍 经度</td><td>' + d.gps.longitude.toFixed(6) + '°</td></tr>';
      html += '<tr><td>📏 海拔</td><td>' + d.gps.altitude.toFixed(2) + ' m</td></tr>';
      html += '<tr><td>🔖 Status</td><td>' + d.gps.status + '</td></tr>';
      html += '</table>';
    } else {
      html += '<p style="color:#94a3b8">⏳ 等待 GPS 数据…</p>';
    }
    html += '</div>';

    // --- Depth ---
    html += '<div class="card"><h2>📊 深度</h2>';
    if (d.depth) {
      html += '<table>';
      html += '<tr><td>📐 分辨率</td><td>' + d.depth.width + '×' + d.depth.height + '</td></tr>';
      html += '<tr><td>📦 大小</td><td>' + (d.depth.size_bytes / 1024).toFixed(1) + ' KB</td></tr>';
      html += '<tr><td>⏱ 时间</td><td>' + (d.depth.timestamp_ns / 1e9).toFixed(3) + ' s</td></tr>';
      html += '<tr><td>🔖 Frame ID</td><td>' + (d.depth.frame_id || '—') + '</td></tr>';
      html += '</table>';
    } else {
      html += '<p style="color:#94a3b8">⏳ 等待深度数据…</p>';
    }
    html += '</div>';

    // --- PointCloud ---
    html += '<div class="card"><h2>☁️ 点云</h2>';
    if (d.pointcloud) {
      html += '<table>';
      html += '<tr><td>📐 尺寸</td><td>' + d.pointcloud.width + '×' + d.pointcloud.height + '</td></tr>';
      html += '<tr><td>📍 点数</td><td>' + d.pointcloud.num_points.toLocaleString() + '</td></tr>';
      html += '<tr><td>📦 大小</td><td>' + (d.pointcloud.size_bytes / 1024).toFixed(1) + ' KB</td></tr>';
      html += '<tr><td>⏱ 时间</td><td>' + d.pointcloud.timestamp_sec + ' s</td></tr>';
      html += '<tr><td>🔖 Frame ID</td><td>' + (d.pointcloud.frame_id || '—') + '</td></tr>';
      html += '</table>';
    } else {
      html += '<p style="color:#94a3b8">⏳ 等待点云数据…</p>';
    }
    html += '</div>';

    root.innerHTML = html;
  }
})();
</script>
</body>
</html>"""


def _build_flask_app(store: SensorDataStore) -> any:
    """创建 Flask 应用实例。"""
    try:
        from flask import Flask, Response, jsonify, request
    except ImportError:
        logger.error(
            "Flask 未安装。请运行: pip install flask  "
            "或者: pip install -r requirements.txt"
        )
        raise

    app = Flask(__name__)

    # ── Web 仪表盘 ────────────────────────────────────────────────
    @app.route("/")
    def dashboard():
        return _HTML_DASHBOARD, 200, {"Content-Type": "text/html; charset=utf-8"}

    # ── API: 所有传感器摘要 ────────────────────────────────────────
    @app.route("/api/all")
    def api_all():
        return jsonify(store.get_summary())

    # ── API: 相机最新帧 (JPEG) ────────────────────────────────────
    @app.route("/api/camera")
    def api_camera():
        frame = store.get_latest_camera()
        if frame is None:
            return jsonify({"error": "No camera data available"}), 404
        return Response(
            frame.jpeg_data,
            mimetype="image/jpeg",
            headers={
                "Cache-Control": "no-cache, no-store, must-revalidate",
                "Pragma": "no-cache",
                "Expires": "0",
            },
        )

    # ── API: IMU ──────────────────────────────────────────────────
    @app.route("/api/imu")
    def api_imu():
        data = store.get_latest_imu()
        if data is None:
            return jsonify({"error": "No IMU data available"}), 404
        ns = data.timestamp / 1_000_000_000.0
        return jsonify({
            "timestamp_sec": round(ns, 3),
            "accel": {"x": data.accel.x, "y": data.accel.y, "z": data.accel.z},
            "gyro": {"x": data.gyro.x, "y": data.gyro.y, "z": data.gyro.z},
            "orientation": {
                "x": data.orientation.x,
                "y": data.orientation.y,
                "z": data.orientation.z,
                "w": data.orientation.w,
            },
            "frame_id": data.frame_id,
        })

    # ── API: GPS ──────────────────────────────────────────────────
    @app.route("/api/gps")
    def api_gps():
        data = store.get_latest_gps()
        if data is None:
            return jsonify({"error": "No GPS data available"}), 404
        ns = data.timestamp / 1_000_000_000.0
        return jsonify({
            "timestamp_sec": round(ns, 3),
            "latitude": data.latitude,
            "longitude": data.longitude,
            "altitude": data.altitude,
            "status": data.status.status,
            "frame_id": data.frame_id,
        })

    # ── API: 深度 ─────────────────────────────────────────────────
    @app.route("/api/depth")
    def api_depth():
        data = store.get_latest_depth()
        if data is None:
            return jsonify({"error": "No depth data available"}), 404
        return jsonify({
            "width": data.width,
            "height": data.height,
            "size_bytes": len(data.depth_data),
            "timestamp_ns": data.timestamp_ns,
            "frame_id": data.frame_id,
        })

    # ── API: 点云 ─────────────────────────────────────────────────
    @app.route("/api/pointcloud")
    def api_pointcloud():
        data = store.get_latest_pointcloud()
        if data is None:
            return jsonify({"error": "No pointcloud data available"}), 404
        n_points = len(data.data) // (data.point_step or 1) if data.data else 0
        return jsonify({
            "width": data.width,
            "height": data.height,
            "num_points": n_points,
            "point_step": data.point_step,
            "row_step": data.row_step,
            "size_bytes": len(data.data),
            "timestamp_ns": data.timestamp,
            "frame_id": data.frame_id,
        })

    # ── MJPEG 流: 相机 ───────────────────────────────────────────
    @app.route("/api/camera/stream.mjpg")
    def api_camera_mjpeg():
        """MJPEG 流 — 持续推送最新相机帧。"""
        def generate():
            last_count = 0
            while True:
                result = store.wait_for_camera(last_count)
                if result is None:
                    # 超时 → 发送 keep-alive 边界
                    yield b"--FRAME\r\nContent-Length: 0\r\n\r\n"
                    continue
                last_count = result
                frame = store.get_latest_camera()
                if frame is None or not frame.jpeg_data:
                    continue
                yield (
                    b"--FRAME\r\n"
                    b"Content-Type: image/jpeg\r\n"
                    b"Content-Length: " + str(len(frame.jpeg_data)).encode() + b"\r\n"
                    b"Cache-Control: no-cache\r\n"
                    b"X-Timestamp: " + str(frame.timestamp_ns).encode() + b"\r\n"
                    b"\r\n"
                    + frame.jpeg_data +
                    b"\r\n"
                )
        return Response(
            generate(),
            mimetype="multipart/x-mixed-replace; boundary=FRAME",
            headers={
                "Cache-Control": "no-cache, no-store, must-revalidate",
                "Pragma": "no-cache",
                "Expires": "0",
                "Connection": "keep-alive",
            },
        )

    # ── SSE 流: 所有传感器 ──────────────────────────────────────
    @app.route("/api/stream")
    def api_sse_stream():
        """SSE (Server-Sent Events) — 持续推送所有传感器数据。"""
        def generate():
            last_counter = 0
            # 先发送一次当前状态
            summary = store.get_summary()
            yield f"data: {json.dumps(summary)}\n\n"
            while True:
                result = store.wait_for_sse_data(last_counter)
                if result is None:
                    # 超时 → 发送注释作为 keep-alive
                    yield ": keepalive\n\n"
                    continue
                last_counter = result
                summary = store.get_summary()
                yield f"data: {json.dumps(summary)}\n\n"
        return Response(
            generate(),
            mimetype="text/event-stream",
            headers={
                "Cache-Control": "no-cache, no-store, must-revalidate",
                "Pragma": "no-cache",
                "Expires": "0",
                "Connection": "keep-alive",
                "X-Accel-Buffering": "no",
            },
        )

    return app


def start_api_server(
    store: SensorDataStore,
    port: int = 8080,
    host: str = "0.0.0.0",
) -> None:
    """在后台线程启动 Flask API 服务器。

    阻塞直到服务器停止。通常从 daemon 线程调用。
    """
    app = _build_flask_app(store)
    logger.info("API server starting on http://%s:%d", host, port)
    try:
        app.run(host=host, port=port, debug=False, use_reloader=False)
    except Exception as e:
        logger.error("API server failed: %s", e)
