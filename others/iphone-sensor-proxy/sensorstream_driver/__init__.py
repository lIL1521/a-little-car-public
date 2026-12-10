"""
sensorstream_driver — 纯 Python 驱动，用于 iPhone SensorStream App 传感器数据。

功能 (Features):
  - WiFi TCP 服务器 (分块 protobuf 消息)
  - 相机 (JPEG)、深度 (16UC1)、IMU、GPS、点云数据
  - 终端横幅与二维码方便连接
  - REST API + MJPEG/SSE 流式仪表盘

使用方式 (Usage):
    python -m sensorstream_driver                    # 推荐
    python -m sensorstream_driver --wifi-port 5678   # 自定义端口

编程接口 (Programmatic API):
    from sensorstream_driver import (
        main,                   # 主入口函数
        start_wifi_server,      # 启动 WiFi 服务器
        SensorDataStore,        # 传感器数据存储
        start_api_server,       # 启动 REST API
        CameraFrame, DepthFrame,
        IMUData, NavSatFix, PointCloud2, SensorMessage,
    )
"""

from __future__ import annotations

from .api import SensorDataStore, start_api_server
from .main import main
from .transport import (
    CameraFrame,
    DepthFrame,
    MessageCallbacks,
    start_wifi_server,
)
from .proto import (
    CameraData,
    DepthImage,
    IMUData,
    NavSatFix,
    PointCloud2,
    SensorMessage,
)

__all__ = [
    "main",
    "SensorDataStore",
    "start_api_server",
    "start_wifi_server",
    "MessageCallbacks",
    "CameraFrame",
    "DepthFrame",
    "CameraData",
    "DepthImage",
    "IMUData",
    "NavSatFix",
    "PointCloud2",
    "SensorMessage",
]
