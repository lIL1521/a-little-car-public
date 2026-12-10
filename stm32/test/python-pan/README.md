# python-pan — 轮盘模拟测试台

# 注意：因本自项目占用大量依赖空间，故不再继续维护，通过qt-pan取代

Qt6 (PySide6) 平面轮盘 + 三路电压电流传感器 + 轮速传感器 + 故障注入 + CSV 录制。
电流按 PWM 自动计算，总线电压固定 12 V，后轮空载转速 530 rpm。
生成的 CSV 供 native 主控离线回放，native C 测试代码无需改动。

## 运行

```bash
cd test/python-pan
./venv/bin/pip install -r requirements.txt
./venv/bin/python wheel_panel.py
```

无界面自检（不拉起窗口）：

```bash
./venv/bin/python wheel_panel.py --selftest
```

## 操作

- **轮盘**：x 向右为正，y 向上为正；拖动被限制在单位圆内。
  - 上 = 前进，右 = 右转。
  - `轮盘自动回正` 勾选时，鼠标松开立刻回中；取消后停在最后位置。
- **归零（一次性）**：轮盘立即回中，并在当前记录行写入 `zero_once` 事件。
- **电压传感器归零（失联）**：三路电压输出 0 V；优先于溢出。
- **电压传感器溢出**：三路电压输出 40.96 V（INA226 量程上限）。
- **轮速传感器归零（失联）**：左右轮计数与线速度输出 0。
- **电流自动计算**：
  - 后驱 A/B 在阿克曼模式下同占空比，`duty = |cmd_y|`。
  - 单电机电流 `I = 0.15 A × duty`（0.15 A 为满占空比空载电流）。
  - 总线电流 `I_bus = I_A + I_B + 总线附加电流`，附加电流默认 0.5 A（即 500 mA），可用滑条调整。
- **总线电压**：固定 12.00 V；A/B 电压默认 12.00 V，可单独调节。
- **轮速传感器**：实时显示左右轮输出轴 rpm、线速度 m/s、计数率 cnt/s。
  - 满占空比直行 = 530 rpm = 1.802 m/s（轮周长 0.204 m）。
  - 转向时按阿克曼几何分配左右轮速；轮速失联时显示“失联”并输出 0。
- **整体控制**：勾选后由主电压同步 A/B；总线电压不受影响。
- **开始记录 CSV**：每 50 ms 写一行到 `records/pan_<时间戳>.csv`，停止/退出时关闭文件。
- **随机写入脏数据**：勾选后每行以随机概率（1%~20% 浮动）整行替换为脏数据，
  类型随机：字母/NaN/Inf/`1e999` 混入数值列、缺列、多列、非法时间、超长行、纯垃圾行。
  这些行应被 native `csv_replay` 计入 `dirty_count` 并跳过，不污染后续回放。

## CSV 格式

| 列 | 含义 |
|---|---|
| `t_ms` | 相对录制开始的毫秒数 |
| `utc` | UTC ISO8601 时间戳 |
| `seq` | 行序号，从 0 开始 |
| `dt_ms` | 距上一行的实际间隔 |
| `joy_x`, `joy_y` | 轮盘坐标，右/上为正，范围 [-1, 1] |
| `cmd_x`, `cmd_y` | native `VehicleCmd_t`：左转为正 / 前进为正；`cmd_x = -joy_x` |
| `auto_center`, `link_mode` | 对应开关状态，0/1 |
| `motor_a_v/i` | 后电机 A 电压 V / 自动电流 A |
| `motor_b_v/i` | 后电机 B 电压 V / 自动电流 A |
| `bus_v/i` | 总线电压 V（固定 12 V）/ 自动电流 A（A+B+附加） |
| `volt_lost`, `volt_overflow`, `wheel_lost` | 故障注入状态，0/1 |
| `wheel_left_counts`, `wheel_right_counts` | 本行 `dt_ms` 内的编码器计数增量（电机轴） |
| `wheel_left_rpm`, `wheel_right_rpm` | 左右轮输出轴转速 rpm；满占空比空载 530 rpm |
| `wheel_left_mps`, `wheel_right_mps` | 估算轮速 m/s；轮速失联时为 0 |
| `events` | 分号分隔的事件：`record_start`、`zero_once`、`volt_lost_on/off`、`volt_overflow_on/off`、`wheel_lost_on/off` |

### native 对接

- `cmd_x` / `cmd_y` 直接填 `VehicleCmd_t{x, y}`。
- `wheel_*_counts` 直接作为 `vehicle_model_speed_from_counts()` 的 `delta_*`，需与 native 配置一致：
  `L=0.18 m`, `W=0.14 m`, `steer=0.5 rad`, `轮周长=0.204 m`, `减速比=18.8`, `CPR=44`,
  `空载输出 530 rpm`（对应 1.802 m/s）。
- 三路 V/I 按 `motor_a, motor_b, bus` 顺序传给 `battery_calc_update()`。
- 电流模型：`I_A = I_B = 0.15 × |cmd_y|`，`I_bus = I_A + I_B + 0.5`。
  若实际母线附加负载不同，在界面“总线附加电流”中调整。
- 电压失联输出 0 V、溢出输出 40.96 V，均超出电池模块正常范围，可触发其拒绝/保持逻辑。