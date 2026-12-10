// 平面轮盘模拟测试台 (Qt6 Widgets): 摇杆 + 三路电压电流传感器 + 故障注入 + CSV 录制.
//
// 坐标约定:
//   - 轮盘: x 向右为正, y 向上为正.
//   - CSV cmd_x: 与 native VehicleCmd_t 对齐, 左转为正, 故 cmd_x = -joy_x.
//   - CSV cmd_y: 前进为正.
//
// CSV 每 50 ms 一行, 供 native 主控离线回放 (test_calc_dataset).
// 构建: cmake -S test/qt-pan -B test/qt-pan/build -G Ninja && cmake --build test/qt-pan/build
// 自检: ./wheel_panel --selftest
// 注：本项目不适用于商业使用，如果需使用，请自行编译并购置QT公司商业版权

#include <cmath>
#include <cstdio>

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMap>
#include <QtCore/QRandomGenerator>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtGui/QCloseEvent>
#include <QtGui/QColor>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPen>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QVBoxLayout>

#ifndef PAN_RECORDS_DIR
#define PAN_RECORDS_DIR "records"
#endif

namespace {

// native 测试配置 (test_calc_vehicle/test_main.cpp)
constexpr double WHEELBASE_M = 0.18;
constexpr double TRACK_M = 0.14;
constexpr double MAX_STEER_RAD = 0.5;
constexpr double WHEEL_CIRCUMFERENCE_M = 0.204;
constexpr double NO_LOAD_OUTPUT_RPM = 530.0;
constexpr double NO_LOAD_LINEAR_MPS = NO_LOAD_OUTPUT_RPM * WHEEL_CIRCUMFERENCE_M / 60.0;
constexpr double GEAR_RATIO = 18.8;
constexpr double ENCODER_CPR = 44.0;
constexpr double VOLT_OVERFLOW_V = 40.96;  // INA226 总线电压量程上限
constexpr double BUS_VOLTAGE_V = 12.0;
constexpr double MOTOR_NO_LOAD_A = 0.15;  // 单电机满占空比空载电流
constexpr double DEFAULT_BUS_CABLE_A = 0.5;  // 总线附加负载 (500 mA)
constexpr int SAMPLE_MS = 50;
constexpr int UI_REFRESH_MS = 100;
constexpr double DIRTY_RATE_MIN = 0.01;  // 脏行注入概率的下限
constexpr double DIRTY_RATE_MAX = 0.20;  // 上限; 每行独立抽一次, 比例不固定

struct Channel
{
    const char *key;
    const char *title;
};
constexpr Channel CHANNELS[] = {{"motor_a", "后电机A"},
                                {"motor_b", "后电机B"},
                                {"bus", "总线"}};

const char *const CSV_FIELDS[] = {
    "t_ms", "utc", "seq", "dt_ms",
    "joy_x", "joy_y", "cmd_x", "cmd_y",
    "auto_center", "link_mode",
    "motor_a_v", "motor_a_i", "motor_b_v", "motor_b_i", "bus_v", "bus_i",
    "volt_lost", "volt_overflow", "wheel_lost",
    "wheel_left_counts", "wheel_right_counts",
    "wheel_left_rpm", "wheel_right_rpm",
    "wheel_left_mps", "wheel_right_mps",
    "events",
};
constexpr int FIELD_COUNT = sizeof(CSV_FIELDS) / sizeof(CSV_FIELDS[0]);

QPointF clamp_to_disc(double x, double y)
{
    const double norm = std::hypot(x, y);
    if (norm <= 1.0)
        return {x, y};
    return {x / norm, y / norm};
}

QPointF cmd_from_joy(double joy_x, double joy_y)
{
    return {0.0 - joy_x, joy_y};
}

QPointF wheel_speeds(double joy_x, double joy_y)
{
    const QPointF joy = clamp_to_disc(joy_x, joy_y);
    const QPointF cmd = cmd_from_joy(joy.x(), joy.y());
    const double v_mps = cmd.y() * NO_LOAD_LINEAR_MPS;
    const double yaw_rate = v_mps * std::tan(cmd.x() * MAX_STEER_RAD) / WHEELBASE_M;
    return {v_mps - yaw_rate * TRACK_M / 2.0, v_mps + yaw_rate * TRACK_M / 2.0};
}

double wheel_rpm(double v_mps)
{
    return v_mps / WHEEL_CIRCUMFERENCE_M * 60.0;
}

int counts_from_mps(double v_mps, double dt_s)
{
    const double counts_per_m = GEAR_RATIO * ENCODER_CPR / WHEEL_CIRCUMFERENCE_M;
    return int(std::lround(v_mps * counts_per_m * dt_s));
}

// 阿克曼后驱 A/B 同占空比; 电流按空载满占空比 0.15 A 等比缩放.
void motor_currents(double joy_x, double joy_y, double bus_cable_a,
                    double *motor_a, double *motor_b, double *bus)
{
    const QPointF joy = clamp_to_disc(joy_x, joy_y);
    const double cmd_y = cmd_from_joy(joy.x(), joy.y()).y();
    const double duty = std::fmin(std::fabs(cmd_y), 1.0);
    *motor_a = MOTOR_NO_LOAD_A * duty;
    *motor_b = *motor_a;
    *bus = *motor_a + *motor_b + bus_cable_a;
}

QString random_chars(QRandomGenerator &rng, int count, const char *pool)
{
    const int pool_len = int(qstrlen(pool));
    QString out;
    for (int i = 0; i < count; ++i)
        out.append(QLatin1Char(pool[rng.bounded(pool_len)]));
    return out;
}

// 把正常行随机改写为一行脏数据, 供 native csv_replay 跳过.
// 类型与位置均随机: 脏字符 / NaN 文本 / 数值溢出 / 缺列 / 多列 /
// 非法时间 / 超长行 / 纯垃圾行.
QString dirty_line(QStringList cells, QRandomGenerator &rng)
{
    const int kind = int(rng.bounded(8));
    const auto cell_index = [&rng](int low, int high) {
        return int(rng.bounded(quint32(low), quint32(high)));
    };
    if (kind == 0) {  // 字母混入数值列
        cells[cell_index(2, 25)] = random_chars(rng, cell_index(1, 6), "abcdefXYZ#@");
    } else if (kind == 1) {  // 无效数值文本
        static const char *const bad[] = {"NaN", "nan", "inf", "-inf", "1e999", "--"};
        cells[cell_index(2, 25)] = QString::fromLatin1(bad[rng.bounded(6)]);
    } else if (kind == 2) {  // 缺列
        cells = cells.mid(0, cell_index(5, 25));
    } else if (kind == 3) {  // 多列
        const int extra = cell_index(1, 4);
        for (int i = 0; i < extra; ++i)
            cells.append(QStringLiteral("junk"));
    } else if (kind == 4) {  // 非法时间
        static const char *const bad[] = {"2026-13-31T09:21:15.085+00:00",
                                         "2026-10-31T09:21:15.085", "yesterday"};
        cells[1] = QString::fromLatin1(bad[rng.bounded(3)]);
    } else if (kind == 5) {  // 超长行 (> CSV_REPLAY_LINE_MAX)
        if (cells.size() > 25)
            cells[25] += QString(400, QLatin1Char('x'));
    } else {  // 纯垃圾行 / 空行
        return random_chars(rng, int(rng.bounded(60)),
                            "!@#$%^&*() abcNaN0123456789");
    }
    return cells.join(QLatin1Char(','));
}

QString fmt(const char *format, double value)
{
    return QString::asprintf(format, value);
}

QString fmt(const char *format, int value)
{
    return QString::asprintf(format, value);
}

}  // namespace

class Joystick : public QWidget
{
    Q_OBJECT

public:
    explicit Joystick(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(320, 320);
    }

    double x() const { return m_x; }
    double y() const { return m_y; }

    void set_auto_center(bool enabled)
    {
        m_auto_center = enabled;
        if (enabled)
            set_position(0.0, 0.0);
    }

    void set_position(double x, double y)
    {
        const QPointF pos = clamp_to_disc(x, y);
        if (qFuzzyCompare(pos.x() + 1.0, m_x + 1.0) &&
            qFuzzyCompare(pos.y() + 1.0, m_y + 1.0))
            return;
        m_x = pos.x();
        m_y = pos.y();
        update();
        emit moved(m_x, m_y);
    }

signals:
    void moved(double x, double y);

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_dragging = true;
            set_from_cursor(event->position());
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_dragging) {
            set_from_cursor(event->position());
            event->accept();
            return;
        }
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_dragging) {
            m_dragging = false;
            if (m_auto_center)
                set_position(0.0, 0.0);
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF pad = pad_rect();
        const QPointF center = pad.center();
        const double radius = pad.width() / 2.0;

        painter.setPen(QPen(QColor("#9aa0a6"), 2.0));
        painter.setBrush(QColor("#fafafa"));
        painter.drawEllipse(pad);

        painter.setPen(QPen(QColor("#d0d4d9"), 1.0));
        painter.drawLine(QPointF(center.x() - radius, center.y()),
                         QPointF(center.x() + radius, center.y()));
        painter.drawLine(QPointF(center.x(), center.y() - radius),
                         QPointF(center.x(), center.y() + radius));
        painter.drawEllipse(center, radius * 0.5, radius * 0.5);

        painter.setPen(QColor("#60656a"));
        painter.drawText(QRectF(center.x() - 20, pad.top() + 2, 40, 16),
                         int(Qt::AlignCenter), QStringLiteral("Y+"));
        painter.drawText(QRectF(pad.right() - 28, center.y() - 8, 24, 16),
                         int(Qt::AlignCenter), QStringLiteral("X+"));

        const QPointF knob(center.x() + m_x * radius, center.y() - m_y * radius);
        painter.setPen(QPen(QColor("#1a5fb4"), 2.0));
        painter.setBrush(QColor("#3584e4"));
        painter.drawEllipse(knob, 18.0, 18.0);
    }

private:
    QRectF pad_rect() const
    {
        const double side = std::fmin(width(), height());
        return QRectF((width() - side) / 2 + 8, (height() - side) / 2 + 8,
                      side - 16, side - 16);
    }

    void set_from_cursor(const QPointF &pos)
    {
        const QRectF pad = pad_rect();
        const double radius = pad.width() / 2.0;
        const QPointF center = pad.center();
        set_position((pos.x() - center.x()) / radius,
                     (center.y() - pos.y()) / radius);
    }

    double m_x = 0.0;
    double m_y = 0.0;
    bool m_dragging = false;
    bool m_auto_center = true;
};

class LabeledSlider : public QWidget
{
    Q_OBJECT

public:
    LabeledSlider(const QString &title, double low, double high, double value,
                  double scale = 100.0, const QString &suffix = QString(),
                  QWidget *parent = nullptr)
        : QWidget(parent), m_title(title), m_suffix(suffix), m_scale(scale)
    {
        m_label = new QLabel(this);
        m_slider = new QSlider(Qt::Horizontal, this);
        m_slider->setRange(int(std::lround(low * scale)),
                           int(std::lround(high * scale)));
        m_slider->setValue(int(std::lround(value * scale)));
        connect(m_slider, &QSlider::valueChanged, this,
                [this](int) { refresh_label(); emit changed(this->value()); });

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(1);
        layout->addWidget(m_label);
        layout->addWidget(m_slider);
        refresh_label();
    }

    double value() const { return m_slider->value() / m_scale; }

    void set_value(double value)
    {
        m_slider->blockSignals(true);
        m_slider->setValue(int(std::lround(value * m_scale)));
        m_slider->blockSignals(false);
        refresh_label();
    }

signals:
    void changed(double value);

private:
    void refresh_label()
    {
        m_label->setText(QStringLiteral("%1 %2%3")
                             .arg(m_title, fmt("%.2f", value()), m_suffix));
    }

    QString m_title;
    QString m_suffix;
    double m_scale;
    QLabel *m_label = nullptr;
    QSlider *m_slider = nullptr;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow()
    {
        setWindowTitle(QStringLiteral("小车轮盘模拟测试 (CSV → native)"));

        m_joystick = new Joystick(this);
        connect(m_joystick, &Joystick::moved, this, [this](double, double) {
            update_joy_label();
            refresh_readouts();
        });
        m_joy_label = new QLabel(this);
        m_auto_center_cb = new QCheckBox(QStringLiteral("轮盘自动回正"), this);
        m_auto_center_cb->setChecked(true);
        connect(m_auto_center_cb, &QCheckBox::toggled, m_joystick,
                &Joystick::set_auto_center);

        m_link_cb = new QCheckBox(QStringLiteral("整体控制（主电压同步 A/B）"), this);
        m_master_v = new LabeledSlider(QStringLiteral("主电压"), 0, 20, BUS_VOLTAGE_V,
                                       100.0, QStringLiteral(" V"), this);
        for (const Channel &channel : CHANNELS) {
            if (qstrcmp(channel.key, "bus") == 0)
                continue;
            m_voltage_sliders.insert(
                QString::fromLatin1(channel.key),
                new LabeledSlider(QStringLiteral("电压"), 0, 20, BUS_VOLTAGE_V, 100.0,
                                  QStringLiteral(" V"), this));
        }
        for (const Channel &channel : CHANNELS) {
            auto *label = new QLabel(this);
            label->setAlignment(Qt::AlignCenter);
            label->setMinimumWidth(80);
            m_current_labels.insert(QString::fromLatin1(channel.key), label);
        }
        m_bus_voltage_label = new QLabel(fmt("%.2f V", BUS_VOLTAGE_V), this);
        m_bus_voltage_label->setAlignment(Qt::AlignCenter);
        m_wheel_label = new QLabel(this);
        m_wheel_label->setStyleSheet(QStringLiteral("font-family: monospace;"));
        m_bus_offset = new LabeledSlider(QStringLiteral("总线附加电流"), 0, 2,
                                         DEFAULT_BUS_CABLE_A, 100.0,
                                         QStringLiteral(" A"), this);
        connect(m_link_cb, &QCheckBox::toggled, this, &MainWindow::set_link);
        connect(m_master_v, &LabeledSlider::changed, this, &MainWindow::apply_master);
        connect(m_bus_offset, &LabeledSlider::changed, this,
                [this](double) { refresh_readouts(); });

        m_zero_btn = new QPushButton(QStringLiteral("归零（一次性）"), this);
        connect(m_zero_btn, &QPushButton::clicked, this, &MainWindow::zero_once);
        m_volt_lost_cb =
            new QCheckBox(QStringLiteral("电压传感器归零（失联）"), this);
        m_volt_overflow_cb = new QCheckBox(
            QStringLiteral("电压传感器溢出 (%1 V)").arg(fmt("%.2f", VOLT_OVERFLOW_V)),
            this);
        m_wheel_lost_cb = new QCheckBox(QStringLiteral("轮速传感器归零（失联）"), this);
        m_dirty_cb =
            new QCheckBox(QStringLiteral("随机写入脏数据（脏字符/无效值）"), this);
        connect(m_volt_lost_cb, &QCheckBox::toggled, this, [this](bool on) {
            log_event(on ? "volt_lost_on" : "volt_lost_off");
        });
        connect(m_volt_overflow_cb, &QCheckBox::toggled, this, [this](bool on) {
            log_event(on ? "volt_overflow_on" : "volt_overflow_off");
        });
        connect(m_wheel_lost_cb, &QCheckBox::toggled, this, [this](bool on) {
            log_event(on ? "wheel_lost_on" : "wheel_lost_off");
        });
        connect(m_volt_lost_cb, &QCheckBox::toggled, this,
                [this](bool) { refresh_readouts(); });
        connect(m_volt_overflow_cb, &QCheckBox::toggled, this,
                [this](bool) { refresh_readouts(); });
        connect(m_wheel_lost_cb, &QCheckBox::toggled, this,
                [this](bool) { refresh_readouts(); });

        m_record_btn = new QPushButton(QStringLiteral("开始记录 CSV"), this);
        connect(m_record_btn, &QPushButton::clicked, this,
                &MainWindow::toggle_record);
        m_record_label = new QLabel(QStringLiteral("未记录"), this);
        m_record_label->setWordWrap(true);

        m_sample_timer.setInterval(SAMPLE_MS);
        connect(&m_sample_timer, &QTimer::timeout, this, &MainWindow::sample);
        m_readout_timer.setInterval(UI_REFRESH_MS);
        connect(&m_readout_timer, &QTimer::timeout, this,
                [this]() { refresh_readouts(); });
        m_readout_timer.start();

        auto *central = new QWidget(this);
        auto *root = new QHBoxLayout(central);
        root->addLayout(build_left(), 1);
        root->addWidget(build_right(), 0);
        setCentralWidget(central);
        resize(900, 700);
        update_joy_label();
        refresh_readouts();
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (m_recording)
            stop_record();
        QMainWindow::closeEvent(event);
    }

private:
    QVBoxLayout *build_left()
    {
        auto *layout = new QVBoxLayout();
        layout->addWidget(m_joystick, 1);
        layout->addWidget(m_joy_label);
        layout->addWidget(m_auto_center_cb);
        layout->addWidget(new QLabel(
            QStringLiteral("拖动圆盘: 上=前进, 右=右转; 松开是否回中由上方开关决定"),
            this));
        return layout;
    }

    QWidget *build_right()
    {
        auto *panel = new QWidget(this);
        panel->setMinimumWidth(430);
        auto *layout = new QVBoxLayout(panel);
        layout->addWidget(build_sensor_group());
        layout->addWidget(build_wheel_group());
        layout->addWidget(build_fault_group());
        layout->addWidget(build_record_group());
        layout->addStretch(1);
        return panel;
    }

    QGroupBox *build_sensor_group()
    {
        auto *group = new QGroupBox(QStringLiteral("电压电流传感器"), this);
        auto *layout = new QVBoxLayout(group);
        layout->addWidget(m_link_cb);
        layout->addWidget(m_master_v);

        auto *grid = new QGridLayout();
        grid->addWidget(new QLabel(QStringLiteral("通道"), this), 0, 0);
        grid->addWidget(new QLabel(QStringLiteral("电压"), this), 0, 1);
        grid->addWidget(new QLabel(QStringLiteral("电流(自动)"), this), 0, 2);
        int row = 1;
        for (const Channel &channel : CHANNELS) {
            const QString key = QString::fromLatin1(channel.key);
            grid->addWidget(new QLabel(QString::fromUtf8(channel.title), this), row, 0);
            if (key == QLatin1String("bus"))
                grid->addWidget(m_bus_voltage_label, row, 1);
            else
                grid->addWidget(m_voltage_sliders.value(key), row, 1);
            grid->addWidget(m_current_labels.value(key), row, 2);
            ++row;
        }
        grid->setColumnStretch(1, 1);
        layout->addLayout(grid);
        layout->addWidget(m_bus_offset);
        return group;
    }

    QGroupBox *build_wheel_group()
    {
        auto *group = new QGroupBox(
            QStringLiteral("轮速传感器 (空载 %1 rpm)").arg(fmt("%.0f", NO_LOAD_OUTPUT_RPM)),
            this);
        auto *layout = new QVBoxLayout(group);
        layout->addWidget(m_wheel_label);
        return group;
    }

    QGroupBox *build_fault_group()
    {
        auto *group = new QGroupBox(QStringLiteral("故障注入"), this);
        auto *layout = new QVBoxLayout(group);
        layout->addWidget(m_zero_btn);
        layout->addWidget(m_volt_lost_cb);
        layout->addWidget(m_volt_overflow_cb);
        layout->addWidget(m_wheel_lost_cb);
        layout->addWidget(m_dirty_cb);
        return group;
    }

    QGroupBox *build_record_group()
    {
        auto *group = new QGroupBox(QStringLiteral("CSV 录制"), this);
        auto *layout = new QVBoxLayout(group);
        layout->addWidget(m_record_btn);
        layout->addWidget(m_record_label);
        return group;
    }

    void set_link(bool enabled)
    {
        for (LabeledSlider *voltage : m_voltage_sliders.values())
            voltage->setEnabled(!enabled);
        if (enabled)
            apply_master(0.0);
    }

    void apply_master(double)
    {
        if (!m_link_cb->isChecked())
            return;
        const double master_v = m_master_v->value();
        for (LabeledSlider *voltage : m_voltage_sliders.values())
            voltage->set_value(master_v);
    }

    void update_joy_label()
    {
        const QPointF joy(m_joystick->x(), m_joystick->y());
        const QPointF cmd = cmd_from_joy(joy.x(), joy.y());
        m_joy_label->setText(
            QStringLiteral("joy=(%1, %2)   cmd=(%3, %4)   pwm=%5")
                .arg(fmt("%+.2f", joy.x()), fmt("%+.2f", joy.y()),
                     fmt("%+.2f", cmd.x()), fmt("%+.2f", cmd.y()),
                     fmt("%.2f", std::fabs(cmd.y()))));
    }

    void refresh_readouts()
    {
        double motor_a = 0.0, motor_b = 0.0, bus = 0.0;
        motor_currents(m_joystick->x(), m_joystick->y(), m_bus_offset->value(),
                       &motor_a, &motor_b, &bus);
        m_current_labels.value(QStringLiteral("motor_a"))->setText(fmt("%.3f A", motor_a));
        m_current_labels.value(QStringLiteral("motor_b"))->setText(fmt("%.3f A", motor_b));
        m_current_labels.value(QStringLiteral("bus"))->setText(fmt("%.3f A", bus));

        double bus_v = BUS_VOLTAGE_V;
        if (m_volt_lost_cb->isChecked())
            bus_v = 0.0;
        else if (m_volt_overflow_cb->isChecked())
            bus_v = VOLT_OVERFLOW_V;
        m_bus_voltage_label->setText(fmt("%.2f V", bus_v));

        const QPointF speeds = wheel_speeds(m_joystick->x(), m_joystick->y());
        QString left_text;
        QString right_text;
        if (m_wheel_lost_cb->isChecked()) {
            left_text = right_text =
                QStringLiteral("失联  (0 rpm, 0 m/s)");
        } else {
            left_text = wheel_text(speeds.x());
            right_text = wheel_text(speeds.y());
        }
        m_wheel_label->setText(QStringLiteral("左轮(A) %1\n右轮(B) %2")
                                   .arg(left_text, right_text));
    }

    static QString wheel_text(double mps)
    {
        return QStringLiteral("%1 rpm  %2 m/s  %3 cnt/s")
            .arg(fmt("%+7.1f", wheel_rpm(mps)), fmt("%+7.3f", mps),
                 fmt("%+6d", counts_from_mps(mps, 1.0)));
    }

    void zero_once()
    {
        m_joystick->set_position(0.0, 0.0);
        update_joy_label();
        refresh_readouts();
        log_event(QStringLiteral("zero_once"));
    }

    void log_event(const QString &name)
    {
        if (m_recording)
            m_events.append(name);
    }

    void toggle_record()
    {
        if (m_recording)
            stop_record();
        else
            start_record();
    }

    void start_record()
    {
        QDir out_dir(QString::fromUtf8(PAN_RECORDS_DIR));
        out_dir.mkpath(QStringLiteral("."));
        const QString stamp = QDateTime::currentDateTime().toString(
            QStringLiteral("yyyyMMdd_HHmmss"));
        QString path = out_dir.filePath(QStringLiteral("pan_%1.csv").arg(stamp));
        for (int suffix = 1; QFileInfo::exists(path); ++suffix)
            path = out_dir.filePath(
                QStringLiteral("pan_%1_%2.csv").arg(stamp).arg(suffix));
        m_path = path;

        m_csv.setFileName(path);
        if (!m_csv.open(QIODevice::WriteOnly | QIODevice::Text)) {
            m_record_label->setText(
                QStringLiteral("打开失败: %1").arg(m_csv.errorString()));
            return;
        }
        QStringList header;
        for (const char *field : CSV_FIELDS)
            header.append(QString::fromLatin1(field));
        write_line(header.join(QLatin1Char(',')));
        m_csv.flush();

        m_clock.start();
        m_last_sample_ms = 0;
        m_seq = 0;
        m_events.clear();
        m_recording = true;
        m_sample_timer.start();

        m_record_btn->setText(QStringLiteral("停止记录"));
        m_record_label->setText(QStringLiteral("记录中: %1").arg(m_path));
        log_event(QStringLiteral("record_start"));
    }

    void stop_record()
    {
        m_sample_timer.stop();
        m_recording = false;
        if (m_csv.isOpen())
            m_csv.close();
        m_record_btn->setText(QStringLiteral("开始记录 CSV"));
        if (!m_path.isEmpty())
            m_record_label->setText(QStringLiteral("已保存: %1").arg(m_path));
    }

    void sample()
    {
        if (!m_recording || !m_csv.isOpen())
            return;

        const qint64 now_ms = m_clock.elapsed();
        const double dt_s =
            std::fmin(std::fmax((now_ms - m_last_sample_ms) / 1000.0, 0.0), 1.0);
        m_last_sample_ms = now_ms;

        const QPointF joy(m_joystick->x(), m_joystick->y());
        const QPointF cmd = cmd_from_joy(joy.x(), joy.y());
        QPointF speeds = wheel_speeds(joy.x(), joy.y());

        const bool wheel_lost = m_wheel_lost_cb->isChecked();
        int left_counts = 0;
        int right_counts = 0;
        if (wheel_lost) {
            speeds = QPointF(0.0, 0.0);
        } else {
            left_counts = counts_from_mps(speeds.x(), dt_s);
            right_counts = counts_from_mps(speeds.y(), dt_s);
        }
        const double left_rpm = wheel_rpm(speeds.x());
        const double right_rpm = wheel_rpm(speeds.y());

        const bool volt_lost = m_volt_lost_cb->isChecked();
        const bool volt_overflow = m_volt_overflow_cb->isChecked();
        double motor_a_v = m_voltage_sliders.value(QStringLiteral("motor_a"))->value();
        double motor_b_v = m_voltage_sliders.value(QStringLiteral("motor_b"))->value();
        double bus_v = BUS_VOLTAGE_V;
        if (volt_lost || volt_overflow) {
            const double forced_v = volt_lost ? 0.0 : VOLT_OVERFLOW_V;
            motor_a_v = motor_b_v = bus_v = forced_v;
        }
        double motor_a_i = 0.0, motor_b_i = 0.0, bus_i = 0.0;
        motor_currents(joy.x(), joy.y(), m_bus_offset->value(), &motor_a_i,
                       &motor_b_i, &bus_i);

        QStringList row;
        row << QString::number(now_ms)
            << QDateTime::currentDateTimeUtc().toString(
                   QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz")) + QStringLiteral("+00:00")
            << QString::number(m_seq) << QString::number(int(std::lround(dt_s * 1000)))
            << fmt("%.4f", joy.x()) << fmt("%.4f", joy.y())
            << fmt("%.4f", cmd.x()) << fmt("%.4f", cmd.y())
            << QString::number(m_auto_center_cb->isChecked() ? 1 : 0)
            << QString::number(m_link_cb->isChecked() ? 1 : 0)
            << fmt("%.3f", motor_a_v) << fmt("%.3f", motor_a_i)
            << fmt("%.3f", motor_b_v) << fmt("%.3f", motor_b_i)
            << fmt("%.3f", bus_v) << fmt("%.3f", bus_i)
            << QString::number(volt_lost ? 1 : 0)
            << QString::number(volt_overflow ? 1 : 0)
            << QString::number(wheel_lost ? 1 : 0)
            << QString::number(left_counts) << QString::number(right_counts)
            << fmt("%.1f", left_rpm) << fmt("%.1f", right_rpm)
            << fmt("%.4f", speeds.x()) << fmt("%.4f", speeds.y())
            << m_events.join(QLatin1Char(';'));
        write_row(row);
        m_csv.flush();
        m_events.clear();
        ++m_seq;
    }

    // 正常写行; 勾选脏数据开关时按随机概率整行替换为脏数据.
    void write_row(const QStringList &row)
    {
        if (m_dirty_cb->isChecked() &&
            m_rng.generateDouble() <
                DIRTY_RATE_MIN + m_rng.generateDouble() * (DIRTY_RATE_MAX - DIRTY_RATE_MIN)) {
            write_line(dirty_line(row, m_rng));
            return;
        }
        write_line(row.join(QLatin1Char(',')));
    }

    void write_line(const QString &line)
    {
        m_csv.write(line.toUtf8());
        m_csv.write("\n");
    }

    Joystick *m_joystick = nullptr;
    QLabel *m_joy_label = nullptr;
    QCheckBox *m_auto_center_cb = nullptr;
    QCheckBox *m_link_cb = nullptr;
    LabeledSlider *m_master_v = nullptr;
    QMap<QString, LabeledSlider *> m_voltage_sliders;
    QMap<QString, QLabel *> m_current_labels;
    QLabel *m_bus_voltage_label = nullptr;
    QLabel *m_wheel_label = nullptr;
    LabeledSlider *m_bus_offset = nullptr;
    QPushButton *m_zero_btn = nullptr;
    QCheckBox *m_volt_lost_cb = nullptr;
    QCheckBox *m_volt_overflow_cb = nullptr;
    QCheckBox *m_wheel_lost_cb = nullptr;
    QCheckBox *m_dirty_cb = nullptr;
    QPushButton *m_record_btn = nullptr;
    QLabel *m_record_label = nullptr;

    QTimer m_sample_timer;
    QTimer m_readout_timer;
    QElapsedTimer m_clock;
    QRandomGenerator m_rng = QRandomGenerator::securelySeeded();
    QFile m_csv;
    QStringList m_events;
    QString m_path;
    qint64 m_last_sample_ms = 0;
    int m_seq = 0;
    bool m_recording = false;
};

namespace {

int g_failures = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        std::fprintf(stderr, "selftest FAILED: %s\n", what);
        ++g_failures;
    }
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

bool run_selftest()
{
    QPointF p = clamp_to_disc(0.0, 0.0);
    check(p.x() == 0.0 && p.y() == 0.0, "clamp origin");

    p = clamp_to_disc(3.0, 4.0);
    check(near(std::hypot(p.x(), p.y()), 1.0), "clamp radius");
    check(near(p.x(), 0.6) && near(p.y(), 0.8), "clamp direction");

    QPointF c = cmd_from_joy(1.0, 0.3);
    check(c.x() == -1.0 && c.y() == 0.3, "cmd_from_joy invert");
    c = cmd_from_joy(-0.5, -0.2);
    check(c.x() == 0.5 && c.y() == -0.2, "cmd_from_joy keep y");

    QPointF speeds = wheel_speeds(0.0, 1.0);
    check(near(speeds.x(), NO_LOAD_LINEAR_MPS), "straight left");
    check(near(speeds.y(), NO_LOAD_LINEAR_MPS), "straight right");
    check(near(wheel_rpm(speeds.x()), NO_LOAD_OUTPUT_RPM), "straight rpm");

    speeds = wheel_speeds(1.0, 1.0);  // 右转: 左轮更快, 且均不超过空载转速
    check(speeds.x() > speeds.y(), "turn left faster");
    check(wheel_rpm(speeds.x()) <= NO_LOAD_OUTPUT_RPM + 1e-6, "turn rpm cap L");
    check(wheel_rpm(speeds.y()) <= NO_LOAD_OUTPUT_RPM + 1e-6, "turn rpm cap R");

    check(counts_from_mps(1.0, 0.05) ==
              int(std::lround(1.0 / WHEEL_CIRCUMFERENCE_M * GEAR_RATIO * ENCODER_CPR * 0.05)),
          "counts scale");

    double ma = 0.0, mb = 0.0, bus = 0.0;
    motor_currents(0.0, 0.0, DEFAULT_BUS_CABLE_A, &ma, &mb, &bus);
    check(ma == 0.0 && mb == 0.0 && near(bus, DEFAULT_BUS_CABLE_A), "idle current");
    motor_currents(0.0, 1.0, DEFAULT_BUS_CABLE_A, &ma, &mb, &bus);
    check(near(ma, MOTOR_NO_LOAD_A) && near(mb, MOTOR_NO_LOAD_A), "full current");
    check(near(bus, 2.0 * MOTOR_NO_LOAD_A + DEFAULT_BUS_CABLE_A), "bus sum");
    motor_currents(0.0, -1.0, DEFAULT_BUS_CABLE_A, &ma, &mb, &bus);
    check(near(ma, MOTOR_NO_LOAD_A) && near(mb, MOTOR_NO_LOAD_A), "reverse current");
    motor_currents(1.0, 0.0, DEFAULT_BUS_CABLE_A, &ma, &mb, &bus);
    check(ma == 0.0 && mb == 0.0 && near(bus, DEFAULT_BUS_CABLE_A), "no duty current");

    QSet<QString> fields;
    for (const char *field : CSV_FIELDS)
        fields.insert(QString::fromLatin1(field));
    check(fields.size() == FIELD_COUNT, "csv fields unique");

    QRandomGenerator rng(7);
    QStringList base_row;
    for (int i = 0; i < FIELD_COUNT; ++i)
        base_row.append(QStringLiteral("1"));
    base_row[1] = QStringLiteral("2026-10-31T09:21:14.935+00:00");
    const QString base = base_row.join(QLatin1Char(','));
    bool any_diff = true;
    bool any_missing = false;
    bool any_number_text = false;
    for (int i = 0; i < 200; ++i) {
        const QString line = dirty_line(base_row, rng);
        any_diff = any_diff && (line != base);
        any_missing = any_missing || line.split(QLatin1Char(',')).size() != FIELD_COUNT;
        any_number_text = any_number_text ||
                          line.contains(QLatin1String("NaN")) ||
                          line.contains(QLatin1String("nan")) ||
                          line.contains(QLatin1String("inf")) ||
                          line.contains(QLatin1String("e999")) ||
                          line.contains(QLatin1String("--"));
    }
    check(any_diff, "dirty line differs");
    check(any_missing, "dirty line column drift");
    check(any_number_text, "dirty line invalid numbers");

    if (g_failures != 0) {
        std::fprintf(stderr, "selftest: %d failure(s)\n", g_failures);
        return false;
    }
    std::printf("selftest ok\n");
    return true;
}

}  // namespace

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--selftest") == 0)
            return run_selftest() ? 0 : 1;
    }

    QApplication app(argc, argv);
    MainWindow window;
    window.show();
    return app.exec();
}

#include "wheel_panel.moc"
