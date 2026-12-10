#!/usr/bin/env python3
"""平面轮盘模拟测试台: 摇杆 + 三路电压电流传感器 + 故障注入 + CSV 录制.

坐标约定:
  - 轮盘: x 向右为正, y 向上为正.
  - CSV cmd_x: 与 native VehicleCmd_t 对齐, 左转为正, 故 cmd_x = -joy_x.
  - CSV cmd_y: 前进为正.

CSV 每 50 ms 一行, 供 native 主控离线回放.
"""
from __future__ import annotations

import argparse
import csv
import math
import random
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

from PySide6.QtCore import QPointF, QRectF, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QMouseEvent, QPainter, QPen
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QPushButton,
    QSlider,
    QVBoxLayout,
    QWidget,
)

# native 测试配置 (test_calc_vehicle/test_main.cpp)
WHEELBASE_M = 0.18
TRACK_M = 0.14
MAX_STEER_RAD = 0.5
WHEEL_CIRCUMFERENCE_M = 0.204
NO_LOAD_OUTPUT_RPM = 530.0
NO_LOAD_LINEAR_MPS = NO_LOAD_OUTPUT_RPM * WHEEL_CIRCUMFERENCE_M / 60.0
GEAR_RATIO = 18.8
ENCODER_CPR = 44.0
VOLT_OVERFLOW_V = 40.96  # INA226 总线电压量程上限
BUS_VOLTAGE_V = 12.0
MOTOR_NO_LOAD_A = 0.15  # 单电机满占空比空载电流
DEFAULT_BUS_CABLE_A = 0.5  # 总线附加负载 (500 mA)
SAMPLE_MS = 50
UI_REFRESH_MS = 100
DIRTY_RATE_MIN = 0.01  # 脏行注入概率的下限
DIRTY_RATE_MAX = 0.20  # 上限; 每行独立抽一次, 比例不固定

CHANNELS = (("motor_a", "后电机A"), ("motor_b", "后电机B"), ("bus", "总线"))

CSV_FIELDS = [
    "t_ms", "utc", "seq", "dt_ms",
    "joy_x", "joy_y", "cmd_x", "cmd_y",
    "auto_center", "link_mode",
    "motor_a_v", "motor_a_i", "motor_b_v", "motor_b_i", "bus_v", "bus_i",
    "volt_lost", "volt_overflow", "wheel_lost",
    "wheel_left_counts", "wheel_right_counts",
    "wheel_left_rpm", "wheel_right_rpm",
    "wheel_left_mps", "wheel_right_mps",
    "events",
]


def clamp_to_disc(x: float, y: float) -> tuple[float, float]:
    """把任意位置夹到单位圆内, 保持方向."""
    norm = math.hypot(x, y)
    if norm <= 1.0:
        return x, y
    return x / norm, y / norm


def cmd_from_joy(joy_x: float, joy_y: float) -> tuple[float, float]:
    """轮盘坐标 -> native 命令: 左转 x 为正, 前进 y 为正."""
    return 0.0 - joy_x, joy_y


def wheel_speeds(joy_x: float, joy_y: float) -> tuple[float, float]:
    """按阿克曼几何估算左右后轮线速度, 满占空比对应 530 rpm 空载转速."""
    joy_x, joy_y = clamp_to_disc(joy_x, joy_y)
    cmd_x, cmd_y = cmd_from_joy(joy_x, joy_y)
    v_mps = cmd_y * NO_LOAD_LINEAR_MPS
    yaw_rate = v_mps * math.tan(cmd_x * MAX_STEER_RAD) / WHEELBASE_M
    return v_mps - yaw_rate * TRACK_M / 2.0, v_mps + yaw_rate * TRACK_M / 2.0


def wheel_rpm(v_mps: float) -> float:
    """轮速线速度 -> 输出轴 rpm."""
    return v_mps / WHEEL_CIRCUMFERENCE_M * 60.0


def counts_from_mps(v_mps: float, dt_s: float) -> int:
    counts_per_m = GEAR_RATIO * ENCODER_CPR / WHEEL_CIRCUMFERENCE_M
    return int(round(v_mps * counts_per_m * dt_s))


def motor_currents(joy_x: float, joy_y: float,
                   bus_cable_a: float) -> tuple[float, float, float]:
    """阿克曼后驱 A/B 同占空比; 电流按空载满占空比 0.15 A 等比缩放."""
    joy_x, joy_y = clamp_to_disc(joy_x, joy_y)
    _cmd_x, cmd_y = cmd_from_joy(joy_x, joy_y)
    duty = min(abs(cmd_y), 1.0)
    motor_a = MOTOR_NO_LOAD_A * duty
    motor_b = motor_a
    return motor_a, motor_b, motor_a + motor_b + bus_cable_a


def dirty_line(row: list, rng: random.Random) -> str:
    """把正常行随机改写为一行脏数据, 供 native csv_replay 跳过.

    类型与位置均随机: 脏字符 / NaN 文本 / 数值溢出 / 缺列 / 多列 /
    非法时间 / 超长行 / 纯垃圾行.
    """
    cells = [str(c) for c in row]
    kind = rng.randrange(8)
    if kind == 0:      # 字母混入数值列
        cells[rng.randrange(2, 25)] = "".join(
            rng.choice("abcdefXYZ#@") for _ in range(rng.randrange(1, 6)))
    elif kind == 1:    # 无效数值文本
        cells[rng.randrange(2, 25)] = rng.choice(
            ("NaN", "nan", "inf", "-inf", "1e999", "--"))
    elif kind == 2:    # 缺列
        cells = cells[:rng.randrange(5, 25)]
    elif kind == 3:    # 多列
        cells += ["junk"] * rng.randrange(1, 4)
    elif kind == 4:    # 非法时间
        cells[1] = rng.choice(("2026-13-31T09:21:15.085+00:00",
                               "2026-10-31T09:21:15.085", "yesterday"))
    elif kind == 5:    # 超长行 (> CSV_REPLAY_LINE_MAX)
        cells[25] += "x" * 400
    else:              # 纯垃圾行 / 空行
        return "".join(rng.choice("!@#$%^&*() abcNaN0123456789")
                       for _ in range(rng.randrange(0, 60)))
    return ",".join(cells)


class Joystick(QWidget):
    moved = Signal(float, float)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._x = 0.0
        self._y = 0.0
        self._dragging = False
        self._auto_center = True
        self.setMinimumSize(320, 320)

    def x(self) -> float:
        return self._x

    def y(self) -> float:
        return self._y

    def set_auto_center(self, enabled: bool) -> None:
        self._auto_center = enabled
        if enabled:
            self.set_position(0.0, 0.0)

    def set_position(self, x: float, y: float) -> None:
        x, y = clamp_to_disc(x, y)
        if math.isclose(x, self._x) and math.isclose(y, self._y):
            return
        self._x, self._y = x, y
        self.update()
        self.moved.emit(x, y)

    def _pad_rect(self) -> QRectF:
        side = min(self.width(), self.height())
        return QRectF((self.width() - side) / 2 + 8,
                      (self.height() - side) / 2 + 8,
                      side - 16, side - 16)

    def _set_from_cursor(self, pos: QPointF) -> None:
        pad = self._pad_rect()
        radius = pad.width() / 2.0
        center = pad.center()
        self.set_position((pos.x() - center.x()) / radius,
                          (center.y() - pos.y()) / radius)

    def mousePressEvent(self, event: QMouseEvent) -> None:
        if event.button() == Qt.MouseButton.LeftButton:
            self._dragging = True
            self._set_from_cursor(event.position())
            event.accept()
            return
        super().mousePressEvent(event)

    def mouseMoveEvent(self, event: QMouseEvent) -> None:
        if self._dragging:
            self._set_from_cursor(event.position())
            event.accept()
            return
        super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event: QMouseEvent) -> None:
        if event.button() == Qt.MouseButton.LeftButton and self._dragging:
            self._dragging = False
            if self._auto_center:
                self.set_position(0.0, 0.0)
            event.accept()
            return
        super().mouseReleaseEvent(event)

    def paintEvent(self, event) -> None:
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        pad = self._pad_rect()
        center = pad.center()
        radius = pad.width() / 2.0

        painter.setPen(QPen(QColor("#9aa0a6"), 2.0))
        painter.setBrush(QColor("#fafafa"))
        painter.drawEllipse(pad)

        painter.setPen(QPen(QColor("#d0d4d9"), 1.0))
        painter.drawLine(QPointF(center.x() - radius, center.y()),
                         QPointF(center.x() + radius, center.y()))
        painter.drawLine(QPointF(center.x(), center.y() - radius),
                         QPointF(center.x(), center.y() + radius))
        painter.drawEllipse(center, radius * 0.5, radius * 0.5)

        painter.setPen(QColor("#60656a"))
        painter.drawText(QRectF(center.x() - 20, pad.top() + 2, 40, 16),
                         int(Qt.AlignmentFlag.AlignCenter), "Y+")
        painter.drawText(QRectF(pad.right() - 28, center.y() - 8, 24, 16),
                         int(Qt.AlignmentFlag.AlignCenter), "X+")

        knob = QPointF(center.x() + self._x * radius,
                       center.y() - self._y * radius)
        painter.setPen(QPen(QColor("#1a5fb4"), 2.0))
        painter.setBrush(QColor("#3584e4"))
        painter.drawEllipse(knob, 18.0, 18.0)
        painter.end()


class LabeledSlider(QWidget):
    changed = Signal(float)

    def __init__(self, title: str, low: float, high: float, value: float,
                 scale: float = 100.0, suffix: str = "", parent=None):
        super().__init__(parent)
        self._title = title
        self._scale = scale
        self._suffix = suffix

        self.label = QLabel()
        self.slider = QSlider(Qt.Orientation.Horizontal)
        self.slider.setRange(round(low * scale), round(high * scale))
        self.slider.setValue(round(value * scale))
        self.slider.valueChanged.connect(self._on_value_changed)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(1)
        layout.addWidget(self.label)
        layout.addWidget(self.slider)
        self._refresh_label()

    def value(self) -> float:
        return self.slider.value() / self._scale

    def set_value(self, value: float) -> None:
        self.slider.blockSignals(True)
        self.slider.setValue(round(value * self._scale))
        self.slider.blockSignals(False)
        self._refresh_label()

    def _refresh_label(self) -> None:
        self.label.setText(f"{self._title} {self.value():.2f}{self._suffix}")

    def _on_value_changed(self, _value: int) -> None:
        self._refresh_label()
        self.changed.emit(self.value())


class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("小车轮盘模拟测试 (CSV → native)")

        self._recording = False
        self._events: list[str] = []
        self._seq = 0
        self._record_start = 0.0
        self._last_sample = 0.0
        self._path: Path | None = None
        self._csv_file = None
        self._writer = None
        self._rng = random.Random()

        self.joystick = Joystick()
        self.joystick.moved.connect(self._on_joy_moved)
        self.joy_label = QLabel()
        self.auto_center_cb = QCheckBox("轮盘自动回正")
        self.auto_center_cb.setChecked(True)
        self.auto_center_cb.toggled.connect(self.joystick.set_auto_center)

        self.link_cb = QCheckBox("整体控制（主电压同步 A/B）")
        self.master_v = LabeledSlider("主电压", 0, 20, BUS_VOLTAGE_V, suffix=" V")
        self.voltage_sliders = {
            "motor_a": LabeledSlider("电压", 0, 20, BUS_VOLTAGE_V, suffix=" V"),
            "motor_b": LabeledSlider("电压", 0, 20, BUS_VOLTAGE_V, suffix=" V"),
        }
        self.current_labels = {key: QLabel() for key, _title in CHANNELS}
        for label in self.current_labels.values():
            label.setAlignment(Qt.AlignmentFlag.AlignCenter)
            label.setMinimumWidth(80)
        self.bus_voltage_label = QLabel(f"{BUS_VOLTAGE_V:.2f} V")
        self.bus_voltage_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.wheel_label = QLabel()
        self.wheel_label.setStyleSheet("font-family: monospace;")
        self.bus_offset = LabeledSlider(
            "总线附加电流", 0, 2, DEFAULT_BUS_CABLE_A, suffix=" A")
        self.link_cb.toggled.connect(self._set_link)
        self.master_v.changed.connect(self._apply_master)
        self.bus_offset.changed.connect(self._refresh_readouts)

        self.zero_btn = QPushButton("归零（一次性）")
        self.zero_btn.clicked.connect(self._zero_once)
        self.volt_lost_cb = QCheckBox("电压传感器归零（失联）")
        self.volt_overflow_cb = QCheckBox(f"电压传感器溢出 ({VOLT_OVERFLOW_V:.2f} V)")
        self.wheel_lost_cb = QCheckBox("轮速传感器归零（失联）")
        self.dirty_cb = QCheckBox("随机写入脏数据（脏字符/无效值）")
        self.volt_lost_cb.toggled.connect(
            lambda on: self._log_event("volt_lost_on" if on else "volt_lost_off"))
        self.volt_overflow_cb.toggled.connect(
            lambda on: self._log_event("volt_overflow_on" if on else "volt_overflow_off"))
        self.wheel_lost_cb.toggled.connect(
            lambda on: self._log_event("wheel_lost_on" if on else "wheel_lost_off"))
        self.volt_lost_cb.toggled.connect(self._refresh_readouts)
        self.volt_overflow_cb.toggled.connect(self._refresh_readouts)
        self.wheel_lost_cb.toggled.connect(self._refresh_readouts)

        self.record_btn = QPushButton("开始记录 CSV")
        self.record_btn.clicked.connect(self._toggle_record)
        self.record_label = QLabel("未记录")
        self.record_label.setWordWrap(True)

        self._sample_timer = QTimer(self)
        self._sample_timer.timeout.connect(self._sample)
        self._readout_timer = QTimer(self)
        self._readout_timer.timeout.connect(self._refresh_readouts)
        self._readout_timer.start(UI_REFRESH_MS)

        central = QWidget()
        root = QHBoxLayout(central)
        root.addLayout(self._build_left(), 1)
        root.addWidget(self._build_right(), 0)
        self.setCentralWidget(central)
        self.resize(900, 700)
        self._update_joy_label()
        self._refresh_readouts()

    def _build_left(self) -> QVBoxLayout:
        layout = QVBoxLayout()
        layout.addWidget(self.joystick, 1)
        layout.addWidget(self.joy_label)
        layout.addWidget(self.auto_center_cb)
        layout.addWidget(QLabel("拖动圆盘: 上=前进, 右=右转; 松开是否回中由上方开关决定"))
        return layout

    def _build_right(self) -> QWidget:
        panel = QWidget()
        panel.setMinimumWidth(430)
        layout = QVBoxLayout(panel)
        layout.addWidget(self._build_sensor_group())
        layout.addWidget(self._build_wheel_group())
        layout.addWidget(self._build_fault_group())
        layout.addWidget(self._build_record_group())
        layout.addStretch(1)
        return panel

    def _build_sensor_group(self) -> QGroupBox:
        group = QGroupBox("电压电流传感器")
        layout = QVBoxLayout(group)
        layout.addWidget(self.link_cb)
        layout.addWidget(self.master_v)

        grid = QGridLayout()
        grid.addWidget(QLabel("通道"), 0, 0)
        grid.addWidget(QLabel("电压"), 0, 1)
        grid.addWidget(QLabel("电流(自动)"), 0, 2)
        for row, (key, title) in enumerate(CHANNELS, start=1):
            grid.addWidget(QLabel(title), row, 0)
            if key == "bus":
                grid.addWidget(self.bus_voltage_label, row, 1)
            else:
                grid.addWidget(self.voltage_sliders[key], row, 1)
            grid.addWidget(self.current_labels[key], row, 2)
        grid.setColumnStretch(1, 1)
        layout.addLayout(grid)
        layout.addWidget(self.bus_offset)
        return group

    def _build_wheel_group(self) -> QGroupBox:
        group = QGroupBox(f"轮速传感器 (空载 {NO_LOAD_OUTPUT_RPM:.0f} rpm)")
        layout = QVBoxLayout(group)
        layout.addWidget(self.wheel_label)
        return group

    def _build_fault_group(self) -> QGroupBox:
        group = QGroupBox("故障注入")
        layout = QVBoxLayout(group)
        layout.addWidget(self.zero_btn)
        layout.addWidget(self.volt_lost_cb)
        layout.addWidget(self.volt_overflow_cb)
        layout.addWidget(self.wheel_lost_cb)
        layout.addWidget(self.dirty_cb)
        return group

    def _build_record_group(self) -> QGroupBox:
        group = QGroupBox("CSV 录制")
        layout = QVBoxLayout(group)
        layout.addWidget(self.record_btn)
        layout.addWidget(self.record_label)
        return group

    def _set_link(self, enabled: bool) -> None:
        for voltage in self.voltage_sliders.values():
            voltage.setEnabled(not enabled)
        if enabled:
            self._apply_master()

    def _apply_master(self, _value=None) -> None:
        if not self.link_cb.isChecked():
            return
        master_v = self.master_v.value()
        for voltage in self.voltage_sliders.values():
            voltage.set_value(master_v)

    def _update_joy_label(self) -> None:
        joy_x, joy_y = self.joystick.x(), self.joystick.y()
        cmd_x, cmd_y = cmd_from_joy(joy_x, joy_y)
        self.joy_label.setText(
            f"joy=({joy_x:+.2f}, {joy_y:+.2f})   cmd=({cmd_x:+.2f}, {cmd_y:+.2f})"
            f"   pwm={abs(cmd_y):.2f}")

    def _on_joy_moved(self, _x: float, _y: float) -> None:
        self._update_joy_label()
        self._refresh_readouts()

    def _currents(self) -> tuple[float, float, float]:
        return motor_currents(self.joystick.x(), self.joystick.y(),
                              self.bus_offset.value())

    def _refresh_readouts(self, *_args) -> None:
        motor_a, motor_b, bus = self._currents()
        self.current_labels["motor_a"].setText(f"{motor_a:.3f} A")
        self.current_labels["motor_b"].setText(f"{motor_b:.3f} A")
        self.current_labels["bus"].setText(f"{bus:.3f} A")
        if self.volt_lost_cb.isChecked():
            bus_v = 0.0
        elif self.volt_overflow_cb.isChecked():
            bus_v = VOLT_OVERFLOW_V
        else:
            bus_v = BUS_VOLTAGE_V
        self.bus_voltage_label.setText(f"{bus_v:.2f} V")

        left_mps, right_mps = wheel_speeds(self.joystick.x(), self.joystick.y())
        if self.wheel_lost_cb.isChecked():
            left_text = right_text = "失联  (0 rpm, 0 m/s)"
        else:
            left_rpm = wheel_rpm(left_mps)
            right_rpm = wheel_rpm(right_mps)
            left_cps = counts_from_mps(left_mps, 1.0)
            right_cps = counts_from_mps(right_mps, 1.0)
            left_text = f"{left_rpm:+7.1f} rpm  {left_mps:+7.3f} m/s  {left_cps:+6d} cnt/s"
            right_text = f"{right_rpm:+7.1f} rpm  {right_mps:+7.3f} m/s  {right_cps:+6d} cnt/s"
        self.wheel_label.setText(f"左轮(A) {left_text}\n右轮(B) {right_text}")

    def _zero_once(self) -> None:
        self.joystick.set_position(0.0, 0.0)
        self._update_joy_label()
        self._refresh_readouts()
        self._log_event("zero_once")

    def _log_event(self, name: str) -> None:
        if self._recording:
            self._events.append(name)

    def _toggle_record(self) -> None:
        if self._recording:
            self._stop_record()
        else:
            self._start_record()

    def _start_record(self) -> None:
        out_dir = Path(__file__).resolve().parent / "records"
        out_dir.mkdir(parents=True, exist_ok=True)
        stamp = datetime.now().strftime('%Y%m%d_%H%M%S')
        self._path = out_dir / f"pan_{stamp}.csv"
        suffix = 1
        while self._path.exists():
            self._path = out_dir / f"pan_{stamp}_{suffix}.csv"
            suffix += 1
        self._csv_file = open(self._path, "w", newline="", encoding="utf-8")
        self._writer = csv.writer(self._csv_file)
        self._writer.writerow(CSV_FIELDS)
        self._csv_file.flush()

        self._record_start = time.monotonic()
        self._last_sample = self._record_start
        self._seq = 0
        self._events.clear()
        self._recording = True
        self._sample_timer.start(SAMPLE_MS)

        self.record_btn.setText("停止记录")
        self.record_label.setText(f"记录中: {self._path}")
        self._log_event("record_start")

    def _stop_record(self) -> None:
        self._sample_timer.stop()
        self._recording = False
        if self._csv_file is not None:
            self._csv_file.close()
            self._csv_file = None
            self._writer = None
        self.record_btn.setText("开始记录 CSV")
        if self._path is not None:
            self.record_label.setText(f"已保存: {self._path}")

    def _sample(self) -> None:
        if not self._recording or self._writer is None or self._csv_file is None:
            return

        now = time.monotonic()
        dt_s = min(max(now - self._last_sample, 0.0), 1.0)
        self._last_sample = now

        joy_x, joy_y = self.joystick.x(), self.joystick.y()
        cmd_x, cmd_y = cmd_from_joy(joy_x, joy_y)
        left_mps, right_mps = wheel_speeds(joy_x, joy_y)

        wheel_lost = self.wheel_lost_cb.isChecked()
        if wheel_lost:
            left_mps = right_mps = 0.0
            left_counts = right_counts = 0
        else:
            left_counts = counts_from_mps(left_mps, dt_s)
            right_counts = counts_from_mps(right_mps, dt_s)
        left_rpm = wheel_rpm(left_mps)
        right_rpm = wheel_rpm(right_mps)

        volt_lost = self.volt_lost_cb.isChecked()
        volt_overflow = self.volt_overflow_cb.isChecked()
        motor_a_v = self.voltage_sliders["motor_a"].value()
        motor_b_v = self.voltage_sliders["motor_b"].value()
        bus_v = BUS_VOLTAGE_V
        if volt_lost or volt_overflow:
            forced_v = 0.0 if volt_lost else VOLT_OVERFLOW_V
            motor_a_v = motor_b_v = bus_v = forced_v
        motor_a_i, motor_b_i, bus_i = self._currents()

        row = [
            int((now - self._record_start) * 1000),
            datetime.now(timezone.utc).isoformat(timespec="milliseconds"),
            self._seq,
            int(round(dt_s * 1000)),
            f"{joy_x:.4f}", f"{joy_y:.4f}", f"{cmd_x:.4f}", f"{cmd_y:.4f}",
            int(self.auto_center_cb.isChecked()),
            int(self.link_cb.isChecked()),
            f"{motor_a_v:.3f}", f"{motor_a_i:.3f}",
            f"{motor_b_v:.3f}", f"{motor_b_i:.3f}",
            f"{bus_v:.3f}", f"{bus_i:.3f}",
            int(volt_lost), int(volt_overflow), int(wheel_lost),
            left_counts, right_counts, f"{left_rpm:.1f}", f"{right_rpm:.1f}",
            f"{left_mps:.4f}", f"{right_mps:.4f}",
            ";".join(self._events),
        ]
        self._write_row(row)
        self._csv_file.flush()
        self._events.clear()
        self._seq += 1

    def _write_row(self, row: list) -> None:
        """正常写行; 勾选脏数据开关时按随机概率整行替换为脏数据."""
        if (self.dirty_cb.isChecked()
                and self._rng.random() < self._rng.uniform(
                    DIRTY_RATE_MIN, DIRTY_RATE_MAX)):
            self._csv_file.write(dirty_line(row, self._rng) + "\n")
        else:
            self._writer.writerow(row)

    def closeEvent(self, event) -> None:
        if self._recording:
            self._stop_record()
        super().closeEvent(event)


def _selftest() -> None:
    assert clamp_to_disc(0.0, 0.0) == (0.0, 0.0)
    x, y = clamp_to_disc(3.0, 4.0)
    assert math.isclose(math.hypot(x, y), 1.0)
    assert math.isclose(x, 0.6) and math.isclose(y, 0.8)

    assert cmd_from_joy(1.0, 0.3) == (-1.0, 0.3)
    assert cmd_from_joy(-0.5, -0.2) == (0.5, -0.2)

    left, right = wheel_speeds(0.0, 1.0)
    assert math.isclose(left, NO_LOAD_LINEAR_MPS)
    assert math.isclose(right, NO_LOAD_LINEAR_MPS)
    assert math.isclose(wheel_rpm(left), NO_LOAD_OUTPUT_RPM)

    left, right = wheel_speeds(1.0, 1.0)  # 右转: 左轮更快, 且均不超过空载转速
    assert left > right
    assert wheel_rpm(left) <= NO_LOAD_OUTPUT_RPM + 1e-6
    assert wheel_rpm(right) <= NO_LOAD_OUTPUT_RPM + 1e-6

    assert counts_from_mps(1.0, 0.05) == round(
        1.0 / WHEEL_CIRCUMFERENCE_M * GEAR_RATIO * ENCODER_CPR * 0.05)

    assert motor_currents(0.0, 0.0, DEFAULT_BUS_CABLE_A) == (
        0.0, 0.0, DEFAULT_BUS_CABLE_A)
    motor_a, motor_b, bus = motor_currents(0.0, 1.0, DEFAULT_BUS_CABLE_A)
    assert math.isclose(motor_a, MOTOR_NO_LOAD_A)
    assert math.isclose(motor_b, MOTOR_NO_LOAD_A)
    assert math.isclose(bus, 2.0 * MOTOR_NO_LOAD_A + DEFAULT_BUS_CABLE_A)
    motor_a, motor_b, _bus = motor_currents(0.0, -1.0, DEFAULT_BUS_CABLE_A)
    assert math.isclose(motor_a, MOTOR_NO_LOAD_A)
    assert math.isclose(motor_b, MOTOR_NO_LOAD_A)
    motor_a, motor_b, bus = motor_currents(1.0, 0.0, DEFAULT_BUS_CABLE_A)
    assert motor_a == 0.0 and motor_b == 0.0
    assert math.isclose(bus, DEFAULT_BUS_CABLE_A)

    assert len(CSV_FIELDS) == len(set(CSV_FIELDS))

    rng = random.Random(7)
    base_row = [1] * len(CSV_FIELDS)
    base_row[1] = "2026-10-31T09:21:14.935+00:00"
    dirty = [dirty_line(base_row, rng) for _ in range(200)]
    assert all(line != ",".join(str(c) for c in base_row) for line in dirty)
    assert any(len(line.split(",")) != len(CSV_FIELDS) for line in dirty)
    assert any(t in line for line in dirty
               for t in ("NaN", "nan", "inf", "e999", "--"))
    print("selftest ok")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--selftest", action="store_true", help="只跑无界面自检")
    args = parser.parse_args()

    if args.selftest:
        _selftest()
        return 0

    app = QApplication(sys.argv[:1])
    window = MainWindow()
    window.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
