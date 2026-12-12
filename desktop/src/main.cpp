#include "hid_worker.h"
#include "key_capture.h"
#include "startup_settings.h"
#include "button_icons.h"

extern "C" {
#include "profile.h"
}

#include <QApplication>
#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace {
class TiltView final : public QWidget {
public:
    TiltView() { setMinimumSize(260, 260); }

    void updateTilt(bool valid, double pitch, double roll, const FootProfile &profile)
    {
        valid_ = valid;
        pitch_ = pitch;
        roll_ = roll;
        trigger_ = profile.engage / 100.0;
        release_ = profile.release / 100.0;
        static constexpr std::array<int, 4> clockwise{ 0, 3, 2, 1 };
        for (unsigned i = 0; i < directions_.size(); ++i) {
            directions_[i] = keyUsageName(profile.keys[clockwise[(i + profile.rotation) % 4]]);
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF center(width() / 2.0, height() / 2.0);
        const double radius = std::min(width(), height()) / 2.0 - 39;
        const double scale = radius / std::max(10.0, trigger_ * 1.2);
        p.setPen(QPen(QColor("#34505d"), 1));
        p.setBrush(QColor("#14242d"));
        p.drawEllipse(center, radius, radius);
        p.drawLine(center - QPointF(radius, 0), center + QPointF(radius, 0));
        p.drawLine(center - QPointF(0, radius), center + QPointF(0, radius));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#69bfae"), 1, Qt::DashLine));
        p.drawEllipse(center, trigger_ * scale, trigger_ * scale);
        p.setPen(QPen(QColor("#557983"), 1));
        p.drawEllipse(center, release_ * scale, release_ * scale);
        p.setPen(QColor("#aec6ce"));
        const QFontMetrics metrics(p.font());
        const auto drawLabel = [&](const QRectF &area, unsigned direction) {
            p.drawText(area, Qt::AlignCenter,
                       metrics.elidedText(directions_[direction], Qt::ElideRight, static_cast<int>(area.width())));
        };
        drawLabel(QRectF(center.x() - 45, center.y() - radius - 24, 90, 21), 0);
        drawLabel(QRectF(center.x() + radius + 2, center.y() - 10, 36, 20), 1);
        drawLabel(QRectF(center.x() - 45, center.y() + radius + 2, 90, 21), 2);
        drawLabel(QRectF(center.x() - radius - 38, center.y() - 10, 36, 20), 3);
        if (valid_) {
            const double length = std::hypot(pitch_, roll_);
            const double projection = length > 0 ? std::min(scale, radius / length) : scale;
            const QPointF dot = center + QPointF(roll_, -pitch_) * projection;
            p.setPen(QPen(QColor("#a5f4da"), 2));
            p.drawLine(center, dot);
            p.setBrush(QColor("#a5f4da"));
            p.drawEllipse(dot, 6, 6);
        }
    }

private:
    bool valid_ = false;
    double pitch_ = 0, roll_ = 0, trigger_ = 3, release_ = 1.5;
    std::array<QString, 4> directions_{ "W", "D", "S", "A" };
};

QDoubleSpinBox *number(double min, double max, double step, int digits, const QString &unit = {})
{
    auto *box = new QDoubleSpinBox;
    box->setRange(min, max);
    box->setDecimals(digits);
    box->setSingleStep(step);
    box->setSuffix(unit);
    return box;
}

class Window final : public QMainWindow {
public:
    Window()
    {
        setWindowTitle(QStringLiteral("STM32 Foot Controller"));
        setMinimumSize(760, 590);
        resize(940, 680);
        auto *root = new QWidget;
        auto *layout = new QVBoxLayout(root);
        layout->setContentsMargins(22, 18, 22, 18);
        layout->setSpacing(14);
        auto *header = new QHBoxLayout;
        auto *title = new QLabel(QStringLiteral("STM32 Foot Controller"));
        title->setObjectName(QStringLiteral("title"));
        connection_ = new QLabel(QStringLiteral("等待 USB 配置接口"));
        keyboardToggle_ = new QPushButton;
        keyboardToggle_->setIconSize(QSize(18, 18));
        header->addWidget(title);
        header->addStretch();
        header->addWidget(connection_);
        header->addWidget(keyboardToggle_);
        layout->addLayout(header);

        auto *columns = new QHBoxLayout;
        columns->setSpacing(16);
        auto *live = new QGroupBox(QStringLiteral("实时姿态"));
        auto *liveLayout = new QVBoxLayout(live);
        state_ = new QLabel(QStringLiteral("等待数据"));
        angles_ = new QLabel(QStringLiteral("Pitch  —       Roll  —"));
        angles_->setObjectName(QStringLiteral("angles"));
        tilt_ = new TiltView;
        accel_ = new QLabel(QStringLiteral("加速度 X / Y / Z  —"));
        gyro_ = new QLabel(QStringLiteral("陀螺仪 X / Y / Z  —"));
        liveLayout->addWidget(state_);
        liveLayout->addWidget(angles_);
        liveLayout->addWidget(tilt_, 1);
        auto *keysLayout = new QHBoxLayout;
        for (int index = 0; index < 4; ++index) {
            keyLabels_[index] = new QLabel(QString(QChar("WASD"[index])));
            keyLabels_[index]->setAlignment(Qt::AlignCenter);
            keyLabels_[index]->setObjectName(QStringLiteral("key"));
            keysLayout->addWidget(keyLabels_[index]);
        }
        liveLayout->addLayout(keysLayout);
        liveLayout->addWidget(accel_);
        liveLayout->addWidget(gyro_);
        columns->addWidget(live, 5);

        auto *settings = new QGroupBox(QStringLiteral("控制设置"));
        auto *form = new QFormLayout;
        auto *right = new QVBoxLayout(settings);
        engage_ = number(.5, 15, .1, 2, QStringLiteral(" °"));
        release_ = number(.01, 14.99, .1, 2, QStringLiteral(" °"));
        alpha_ = number(0, .9995, .005, 4);
        hysteresis_ = number(0, 15, .5, 2, QStringLiteral(" °"));
        form->addRow(QStringLiteral("触发角"), engage_);
        form->addRow(QStringLiteral("释放角"), release_);
        form->addRow(QStringLiteral("互补滤波系数"), alpha_);
        form->addRow(QStringLiteral("方向迟滞"), hysteresis_);
        rotation_ = new QComboBox;
        for (int quarterTurns = 0; quarterTurns <= 3; ++quarterTurns) {
            rotation_->addItem(QStringLiteral("%1°").arg(quarterTurns * 90), quarterTurns);
        }
        form->addRow(QStringLiteral("方向顺时针旋转"), rotation_);
        auto *axes = new QHBoxLayout;
        for (auto &axis : axes_) {
            axis = new QComboBox;
            for (int sign : {1, -1}) {
                for (int i = 1; i <= 3; ++i) {
                    axis->addItem(QString(sign == 1 ? "+" : "-") + QChar('X' + i - 1), sign * i);
                }
            }
            axes->addWidget(axis);
        }
        form->addRow(QStringLiteral("安装轴（前／左／上）"), axes);
        auto *inversion = new QHBoxLayout;
        pitchReverse_ = new QCheckBox(QStringLiteral("反转 Pitch"));
        rollReverse_ = new QCheckBox(QStringLiteral("反转 Roll"));
        inversion->addWidget(pitchReverse_);
        inversion->addWidget(rollReverse_);
        form->addRow(inversion);

        auto *mapping = new QGridLayout;
        for (int i = 0; i < 4; ++i) {
            recordButtons_[i] = new QPushButton;
            recordButtons_[i]->setIcon(uiIcon(UiIcon::Record));
            recordButtons_[i]->setIconSize(QSize(18, 18));
            recordButtons_[i]->setToolTip(QStringLiteral("点击后按下要绑定的键"));
            connect(recordButtons_[i], &QPushButton::clicked, this, [this, i] { recordKey(i); });
            mapping->addWidget(recordButtons_[i], i / 2, i % 2);
        }
        form->addRow(QStringLiteral("录制方向键"), mapping);
        monitor_ = new QCheckBox(QStringLiteral("仅监控"));
        auto *modes = new QHBoxLayout;
        modes->addWidget(monitor_);
#ifdef Q_OS_WIN
        startup_ = new QCheckBox(QStringLiteral("登录 Windows 时启动"));
        modes->addWidget(startup_);
#endif
        modes->addStretch();
        form->addRow(modes);
        right->addLayout(form);

        auto addButtons = [right](std::initializer_list<QPushButton *> buttons) {
            auto *row = new QHBoxLayout;
            for (auto *button : buttons) row->addWidget(button);
            right->addLayout(row);
        };
        apply_ = new QPushButton(uiIcon(UiIcon::Apply), QStringLiteral("应用设置"));
        save_ = new QPushButton(uiIcon(UiIcon::Save), QStringLiteral("保存到设备"));
        save_->setObjectName(QStringLiteral("primary"));
        level_ = new QPushButton(uiIcon(UiIcon::Level), QStringLiteral("校准水平"));
        zero_ = new QPushButton(uiIcon(UiIcon::Center), QStringLiteral("以当前姿态回零"));
        defaults_ = new QPushButton(uiIcon(UiIcon::Defaults), QStringLiteral("恢复默认"));
        auto *import = new QPushButton(uiIcon(UiIcon::Import), QStringLiteral("导入"));
        auto *exportFile = new QPushButton(uiIcon(UiIcon::Export), QStringLiteral("导出"));
        addButtons({ apply_, save_ });
        addButtons({ level_, zero_ });
        addButtons({ defaults_, import, exportFile });
        message_ = new QLabel(QStringLiteral("连接带配置接口的 Foot Controller"));
        message_->setWordWrap(true);
        right->addWidget(message_);
        right->addStretch();
        columns->addWidget(settings, 5);
        layout->addLayout(columns, 1);
        setCentralWidget(root);

        const auto changed = [this] {
            if (!loading_) {
                editing_ = true;
                updateButtons();
            }
        };
        for (auto *box : { engage_, release_, alpha_, hysteresis_ }) {
            connect(box, &QDoubleSpinBox::valueChanged, this, changed);
        }
        for (auto *axis : axes_) connect(axis, &QComboBox::currentIndexChanged, this, changed);
        connect(rotation_, &QComboBox::currentIndexChanged, this, changed);
        for (auto *check : { pitchReverse_, rollReverse_ }) {
            connect(check, &QCheckBox::toggled, this, changed);
        }
        setProfile(foot_profile_default());

        connect(apply_, &QPushButton::clicked, this, [this] { apply(false); });
        connect(keyboardToggle_, &QPushButton::clicked, this, &Window::toggleKeyboard);
        connect(save_, &QPushButton::clicked, this, [this] { apply(true); });
        connect(level_, &QPushButton::clicked, this, [this] { send(FOOT_CMD_LEVEL); });
        connect(zero_, &QPushButton::clicked, this, [this] { send(FOOT_CMD_NEUTRAL); });
        connect(defaults_, &QPushButton::clicked, this, [this] {
            if (online_) {
                send(FOOT_CMD_DEFAULTS);
            } else {
                setProfile(foot_profile_default());
                editing_ = true;
            }
        });
        connect(monitor_, &QCheckBox::toggled, this, [this](bool enabled) {
            if (!loading_) send(FOOT_CMD_MONITOR, {}, enabled ? FOOT_STATUS_MONITOR : 0);
        });
        connect(import, &QPushButton::clicked, this, [this] { importProfile(); });
        connect(exportFile, &QPushButton::clicked, this, [this] { exportProfile(); });

#ifdef Q_OS_WIN
        syncStartupCheckbox();
        connect(startup_, &QCheckBox::toggled, this, [this](bool enabled) {
            auto settings = startupRegistry();
            const bool success = startup::setEnabled(settings, QCoreApplication::applicationFilePath(), enabled);
            syncStartupCheckbox();
            message_->setText(!success ? QStringLiteral("无法更改登录启动设置。")
                : enabled ? QStringLiteral("下次登录 Windows 时会在托盘启动。")
                          : QStringLiteral("已关闭登录启动。"));
        });
#endif

        setupTray();
        worker_ = new HidWorker;
        worker_->moveToThread(&thread_);
        connect(&thread_, &QThread::started, worker_, &HidWorker::start);
        connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
        connect(worker_, &HidWorker::linkChanged, this, [this](const QString &serial) {
            online_ = !serial.isEmpty();
            connection_->setText(online_ ? QStringLiteral("USB 已连接") : QStringLiteral("等待 USB 配置接口"));
            connection_->setToolTip(serial);
            if (!online_) {
                state_->setText(QStringLiteral("USB 已断开"));
                angles_->setText(QStringLiteral("Pitch  —       Roll  —"));
                accel_->setText(QStringLiteral("加速度 X / Y / Z  —"));
                gyro_->setText(QStringLiteral("陀螺仪 X / Y / Z  —"));
                markKeys(0, formProfile());
                tilt_->updateTilt(false, 0, 0, formProfile());
            }
            updateButtons();
        });
        connect(worker_, &HidWorker::reportReceived, this, [this](const QByteArray &data) { read(data); });
        connect(worker_, &HidWorker::completed, this, [this](int cmd, int result) { complete(cmd, result); });
        updateButtons();
        thread_.start();
    }

    ~Window() override { thread_.quit(); thread_.wait(); }

    bool canUseTray() const
    {
        return tray_ && QSystemTrayIcon::isSystemTrayAvailable();
    }

    void showFromTray()
    {
        if (isMinimized()) showNormal();
        else show();
        raise();
        activateWindow();
    }

    void exitApplication()
    {
        exiting_ = true;
        if (tray_) tray_->hide();
        close();
        QApplication::quit();
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (!exiting_ && canUseTray()) {
            event->ignore();
            hide();
        } else {
            QMainWindow::closeEvent(event);
        }
    }

    void changeEvent(QEvent *event) override
    {
        QMainWindow::changeEvent(event);
        if (event->type() == QEvent::WindowStateChange && isMinimized() && canUseTray()) {
            QTimer::singleShot(0, this, [this] {
                if (isMinimized() && canUseTray()) hide();
            });
        }
    }

private:
#ifdef Q_OS_WIN
    static QSettings startupRegistry()
    {
        return QSettings(QStringLiteral(R"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run)"),
                         QSettings::NativeFormat);
    }

    void syncStartupCheckbox()
    {
        auto settings = startupRegistry();
        const auto state = startup::state(settings, QCoreApplication::applicationFilePath());
        const QSignalBlocker blocker(startup_);
        startup_->setChecked(state != startup::State::Disabled);
        startup_->setToolTip(state == startup::State::OtherPath
            ? QStringLiteral("登录启动仍指向另一个位置。取消后重新勾选可改用当前 EXE。")
            : QStringLiteral("登录后在系统托盘启动"));
    }
#endif

    void setupTray()
    {
        tray_ = new QSystemTrayIcon(QApplication::windowIcon(), this);
        auto *menu = new QMenu(this);
        auto *open = menu->addAction(uiIcon(UiIcon::Open), QStringLiteral("打开主窗口"),
                                     this, &Window::showFromTray);
        open->setIconVisibleInMenu(true);
        trayKeyboardToggle_ = menu->addAction(QString(), this, &Window::toggleKeyboard);
        trayKeyboardToggle_->setIconVisibleInMenu(true);
        menu->addSeparator();
        auto *quit = menu->addAction(uiIcon(UiIcon::Quit), QStringLiteral("退出程序"),
                                     this, &Window::exitApplication);
        quit->setIconVisibleInMenu(true);
        tray_->setContextMenu(menu);
        connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) showFromTray();
        });
        tray_->show();
    }

    void toggleKeyboard()
    {
        if (!online_ || pending_) return;
        FootProfile profile = deviceProfile_;
        profile.output_enabled = !profile.output_enabled;
        togglingOutput_ = true;
        sendProfile(profile);
    }

    FootProfile formProfile() const
    {
        FootProfile p{};
        p.engage = static_cast<uint16_t>(std::lround(engage_->value() * 100));
        p.release = static_cast<uint16_t>(std::lround(release_->value() * 100));
        p.alpha = static_cast<uint16_t>(std::lround(alpha_->value() * 10000));
        p.hysteresis = static_cast<uint16_t>(std::lround(hysteresis_->value() * 100));
        p.inversion = (pitchReverse_->isChecked() ? 1 : 0) | (rollReverse_->isChecked() ? 2 : 0);
        p.output_enabled = draftOutputEnabled_;
        p.rotation = static_cast<uint8_t>(rotation_->currentData().toInt());
        for (int i = 0; i < 3; ++i) p.axes[i] = static_cast<int8_t>(axes_[i]->currentData().toInt());
        std::copy(boundKeys_.begin(), boundKeys_.end(), p.keys);
        return p;
    }

    void setProfile(const FootProfile &p)
    {
        loading_ = true;
        engage_->setValue(p.engage / 100.0);
        release_->setValue(p.release / 100.0);
        alpha_->setValue(p.alpha / 10000.0);
        hysteresis_->setValue(p.hysteresis / 100.0);
        pitchReverse_->setChecked(p.inversion & 1);
        rollReverse_->setChecked(p.inversion & 2);
        draftOutputEnabled_ = p.output_enabled;
        rotation_->setCurrentIndex(rotation_->findData(p.rotation));
        for (int i = 0; i < 3; ++i) axes_[i]->setCurrentIndex(axes_[i]->findData(p.axes[i]));
        std::copy_n(p.keys, boundKeys_.size(), boundKeys_.begin());
        showBindings();
        loading_ = false;
    }

    void showBindings()
    {
        for (unsigned i = 0; i < boundKeys_.size(); ++i) {
            recordButtons_[i]->setText(QStringLiteral("%1 → %2")
                                           .arg(QChar("WASD"[i])).arg(keyUsageName(boundKeys_[i])));
        }
    }

    void recordKey(unsigned direction)
    {
        KeyCaptureDialog dialog(QString(QChar("WASD"[direction])), this);
        if (dialog.exec() != QDialog::Accepted || dialog.usage() == boundKeys_[direction]) return;

        const auto next = static_cast<uint8_t>(dialog.usage());
        const auto previous = std::find(boundKeys_.begin(), boundKeys_.end(), next);
        if (previous != boundKeys_.end()) {
            const auto other = std::distance(boundKeys_.begin(), previous);
            std::swap(*previous, boundKeys_[direction]);
            message_->setText(QStringLiteral("已交换 %1 和 %2 的键位。")
                                  .arg(QChar("WASD"[direction])).arg(QChar("WASD"[other])));
        } else {
            boundKeys_[direction] = next;
            message_->setText(QStringLiteral("已录制 %1，点击应用设置生效。").arg(keyUsageName(next)));
        }
        editing_ = true;
        showBindings();
        updateButtons();
    }

    void markKeys(unsigned mask, const FootProfile &profile)
    {
        for (int i = 0; i < 4; ++i) {
            const bool pressed = (mask & (1U << i)) != 0;
            keyLabels_[i]->setText(keyUsageName(profile.keys[i]));
            keyLabels_[i]->setStyleSheet(pressed ? QStringLiteral("background:#9ce9d0;color:#142a2a;")
                                                : QStringLiteral("background:#223841;color:#cee0e4;"));
        }
    }

    void updateButtons()
    {
        const bool active = online_ && !pending_;
        apply_->setEnabled(active && editing_);
        save_->setEnabled(active);
        level_->setEnabled(active);
        zero_->setEnabled(active);
        monitor_->setEnabled(active);
        keyboardToggle_->setEnabled(active);
        const bool output = deviceProfile_.output_enabled;
        const auto action = output ? QStringLiteral("禁用键盘") : QStringLiteral("启用键盘");
        const auto icon = uiIcon(output ? UiIcon::KeyboardOff : UiIcon::KeyboardOn);
        keyboardToggle_->setText(action);
        keyboardToggle_->setIcon(icon);
        if (trayKeyboardToggle_) {
            trayKeyboardToggle_->setEnabled(active);
            trayKeyboardToggle_->setText(action);
            trayKeyboardToggle_->setIcon(icon);
            tray_->setToolTip(QStringLiteral("STM32 Foot Controller\n%1").arg(!online_
                ? QStringLiteral("USB 未连接")
                : output ? QStringLiteral("键盘已启用") : QStringLiteral("键盘已禁用")));
        }
        rotation_->setEnabled(!pending_ && (!online_ || rotationSupported_));
        rotation_->setToolTip(online_ && !rotationSupported_ ? QStringLiteral("升级固件后可用") : QString{});
        for (auto *button : recordButtons_) button->setEnabled(!pending_);
        defaults_->setEnabled(!pending_);
    }

    void send(int cmd, const QByteArray &config = {}, int flags = 0)
    {
        if (!online_ || pending_) return;
        pending_ = true;
        message_->setText(QStringLiteral("等待设备确认…"));
        updateButtons();
        QMetaObject::invokeMethod(worker_, "submit", Qt::QueuedConnection, Q_ARG(int, cmd),
                                  Q_ARG(QByteArray, config), Q_ARG(int, flags));
    }

    void apply(bool save)
    {
        if (!editing_ && save) {
            send(FOOT_CMD_SAVE);
            return;
        }
        const auto p = formProfile();
        if (p.rotation != 0 && !rotationSupported_) {
            message_->setText(QStringLiteral("设备固件需要升级才能应用方向旋转。"));
            return;
        }
        if (!foot_profile_valid(&p)) {
            message_->setText(QStringLiteral("请检查释放角小于触发角、安装轴为右手坐标系、四个键互不重复。"));
            return;
        }
        saveAfterApply_ = save;
        sendProfile(p);
    }

    void sendProfile(const FootProfile &profile)
    {
        QByteArray bytes(FOOT_CONFIG_LEN, '\0');
        foot_profile_encode(&profile, reinterpret_cast<uint8_t *>(bytes.data()));
        send(FOOT_CMD_APPLY, bytes);
    }

    void complete(int cmd, int result)
    {
        pending_ = false;
        const bool saveNext = saveAfterApply_ && cmd == FOOT_CMD_APPLY && result == FOOT_RESULT_OK;
        const bool toggled = togglingOutput_ && cmd == FOOT_CMD_APPLY;
        saveAfterApply_ = false;
        togglingOutput_ = false;
        if (result == FOOT_RESULT_OK) {
            if (toggled) {
                draftOutputEnabled_ = deviceProfile_.output_enabled;
            } else if (cmd == FOOT_CMD_APPLY || cmd == FOOT_CMD_DEFAULTS) {
                editing_ = false;
                setProfile(deviceProfile_);
            }
            if (toggled) {
                message_->setText(!deviceProfile_.output_enabled ? QStringLiteral("键盘输出已禁用。")
                    : monitor_->isChecked() ? QStringLiteral("键盘已启用，取消仅监控后可输出。")
                                            : QStringLiteral("键盘已启用，回中后可输出。"));
            } else if (cmd == FOOT_CMD_SAVE) {
                message_->setText(QStringLiteral("设备已确认保存到 Flash。"));
            } else if (cmd == FOOT_CMD_LEVEL || cmd == FOOT_CMD_NEUTRAL) {
                message_->setText(QStringLiteral("校准已开始。请保持静止，直到姿态就绪。"));
            } else {
                message_->setText(QStringLiteral("设备已确认设置。"));
            }
        } else {
            QString error = QStringLiteral("设备拒绝该操作。");
            if (result == -2) error = QStringLiteral("等待设备确认超时。");
            if (result == -1) error = QStringLiteral("USB 通信中断。");
            if (result == FOOT_RESULT_BUSY) error = QStringLiteral("设备正在校准或保存，请稍后重试。");
            if (result == FOOT_RESULT_FLASH_ERROR) error = QStringLiteral("Flash 保存失败。");
            message_->setText(error);
        }
        updateButtons();
        if (saveNext) send(FOOT_CMD_SAVE);
    }

    void read(const QByteArray &data)
    {
        if (data.size() != FOOT_REPORT_LEN) return;
        const auto *r = reinterpret_cast<const uint8_t *>(data.constData());
        const auto profile = foot_profile_decode(r + FOOT_R_CONFIG);
        if (!foot_profile_valid(&profile)) return;
        bool supportsRotation = (r[FOOT_R_CAPABILITIES] & FOOT_CAP_ROTATION) != 0;
        if (supportsRotation != rotationSupported_) {
            rotationSupported_ = supportsRotation;
            updateButtons();
        }
        deviceProfile_ = profile;
        if (keyboardToggle_->text() != (profile.output_enabled ? QStringLiteral("禁用键盘")
                                                              : QStringLiteral("启用键盘"))) {
            updateButtons();
        }
        if (!editing_ && !pending_) setProfile(profile);
        const int flags = r[FOOT_R_FLAGS];
        loading_ = true;
        monitor_->setChecked(flags & FOOT_STATUS_MONITOR);
        loading_ = false;
        const bool valid = flags & FOOT_STATUS_READY;
        QString state;
        if (flags & FOOT_STATUS_CALIBRATING) state = QStringLiteral("正在校准，请静置");
        else if (!valid) state = QStringLiteral("姿态数据无效");
        else if (flags & FOOT_STATUS_MONITOR) state = QStringLiteral("仅监控，键盘已释放");
        else if (!(flags & FOOT_STATUS_OUTPUT_ENABLED)) state = QStringLiteral("键盘输出已禁用");
        else if (flags & FOOT_STATUS_ARMED) state = QStringLiteral("键盘已就绪");
        else state = QStringLiteral("等待回中");
        if (flags & FOOT_STATUS_DIRTY) state += QStringLiteral("  ·  设备设置未保存");
        state_->setText(state);
        state_->setToolTip(r[FOOT_R_FAULT] ? QStringLiteral("诊断码 %1").arg(r[FOOT_R_FAULT]) : QString{});
        const auto signed16 = [r](int offset) { return static_cast<int16_t>(foot_read16(r + offset)); };
        const double pitch = signed16(FOOT_R_PITCH) / 100.0;
        const double roll = signed16(FOOT_R_ROLL) / 100.0;
        angles_->setText(valid ? QStringLiteral("Pitch  %1°     Roll  %2°").arg(pitch, 0, 'f', 2).arg(roll, 0, 'f', 2)
                               : QStringLiteral("Pitch  —       Roll  —"));
        tilt_->updateTilt(valid, pitch, roll, profile);
        markKeys(r[FOOT_R_KEYS], profile);
        auto triplet = [&](int offset, double scale) {
            return QStringLiteral("%1 / %2 / %3")
                .arg(signed16(offset) / scale, 0, 'f', 2)
                .arg(signed16(offset + 2) / scale, 0, 'f', 2)
                .arg(signed16(offset + 4) / scale, 0, 'f', 2);
        };
        const double gyroScale = foot_read16(r + FOOT_R_GYRO_SCALE) / 10.0;
        accel_->setText(QStringLiteral("加速度 X / Y / Z    %1 g").arg(triplet(FOOT_R_ACCEL, 16384.0)));
        gyro_->setText(gyroScale > 0 ? QStringLiteral("陀螺仪 X / Y / Z    %1 °/s")
                                        .arg(triplet(FOOT_R_GYRO, gyroScale)) : QStringLiteral("陀螺仪 X / Y / Z  —"));
    }

    void exportProfile()
    {
        const FootProfile p = formProfile();
        if (!foot_profile_valid(&p)) {
            message_->setText(QStringLiteral("无法导出无效设置。"));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 Foot Controller 配置"),
                                                      QStringLiteral("foot-controller.json"), QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        QJsonObject json{
            { "version", 1 }, { "engage_centidegrees", p.engage }, { "release_centidegrees", p.release },
            { "alpha_x10000", p.alpha }, { "hysteresis_centidegrees", p.hysteresis },
            { "axes", QJsonArray{ p.axes[0], p.axes[1], p.axes[2] } },
            { "keys", QJsonArray{ p.keys[0], p.keys[1], p.keys[2], p.keys[3] } },
            { "inversion", p.inversion }, { "keyboard_enabled", p.output_enabled },
            { "rotation_degrees", p.rotation * 90 },
        };
        const QByteArray bytes = QJsonDocument(json).toJson();
        QSaveFile file(path);
        const bool ok = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
        message_->setText(ok ? QStringLiteral("配置已导出。") : QStringLiteral("导出失败。"));
    }

    void importProfile()
    {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("导入 Foot Controller 配置"),
                                                      {}, QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 65536) {
            message_->setText(QStringLiteral("无法读取配置文件。"));
            return;
        }
        const auto json = QJsonDocument::fromJson(file.readAll()).object();
        const auto axes = json.value("axes").toArray();
        const auto keys = json.value("keys").toArray();
        auto getInt = [](const QJsonValue &value, int min, int max, bool &valid) {
            const double raw = value.toDouble(max + 1);
            if (raw < min || raw > max || std::floor(raw) != raw) {
                valid = false;
                return 0;
            }
            return static_cast<int>(raw);
        };
        bool valid = json.value("version").toInt() == 1 && axes.size() == 3 && keys.size() == 4 &&
                     json.value("keyboard_enabled").isBool();
        if (valid) {
            FootProfile p{};
            p.engage = getInt(json.value("engage_centidegrees"), 50, 1500, valid);
            p.release = getInt(json.value("release_centidegrees"), 1, 1499, valid);
            p.alpha = getInt(json.value("alpha_x10000"), 0, 9995, valid);
            p.hysteresis = getInt(json.value("hysteresis_centidegrees"), 0, 1500, valid);
            p.inversion = getInt(json.value("inversion"), 0, 3, valid);
            p.output_enabled = json.value("keyboard_enabled").toBool();
            if (json.contains("rotation_degrees")) {
                const int degrees = getInt(json.value("rotation_degrees"), 0, 270, valid);
                valid = valid && degrees % 90 == 0;
                p.rotation = static_cast<uint8_t>(degrees / 90);
            }
            for (int i = 0; i < 3; ++i) p.axes[i] = getInt(axes[i], -3, 3, valid);
            for (int i = 0; i < 4; ++i) p.keys[i] = getInt(keys[i], 4, 0x65, valid);
            if (valid && foot_profile_valid(&p)) {
                setProfile(p);
                editing_ = true;
                updateButtons();
                message_->setText(p.output_enabled ? QStringLiteral("配置已导入，包含启用键盘，点击应用生效。")
                                                   : QStringLiteral("配置已导入，包含禁用键盘，点击应用生效。"));
                return;
            }
        }
        message_->setText(QStringLiteral("配置文件格式或数值无效。"));
    }

    QThread thread_;
    HidWorker *worker_ = nullptr;
    TiltView *tilt_ = nullptr;
    QLabel *connection_ = nullptr, *state_ = nullptr, *angles_ = nullptr, *accel_ = nullptr,
           *gyro_ = nullptr, *message_ = nullptr;
    QDoubleSpinBox *engage_ = nullptr, *release_ = nullptr, *alpha_ = nullptr, *hysteresis_ = nullptr;
    QCheckBox *pitchReverse_ = nullptr, *rollReverse_ = nullptr, *monitor_ = nullptr;
#ifdef Q_OS_WIN
    QCheckBox *startup_ = nullptr;
#endif
    QSystemTrayIcon *tray_ = nullptr;
    QAction *trayKeyboardToggle_ = nullptr;
    QComboBox *rotation_ = nullptr;
    QPushButton *apply_ = nullptr, *save_ = nullptr, *defaults_ = nullptr, *level_ = nullptr,
                *zero_ = nullptr, *keyboardToggle_ = nullptr;
    std::array<QLabel *, 4> keyLabels_{};
    std::array<QPushButton *, 4> recordButtons_{};
    std::array<uint8_t, 4> boundKeys_{};
    std::array<QComboBox *, 3> axes_{};
    FootProfile deviceProfile_ = foot_profile_default();
    bool loading_ = false, online_ = false, editing_ = false, pending_ = false, saveAfterApply_ = false;
    bool rotationSupported_ = false;
    bool draftOutputEnabled_ = true, togglingOutput_ = false;
    bool exiting_ = false;
};

bool activateRunningWindow(const QString &name, bool background)
{
    if (background) return true;
    QLocalSocket socket;
    for (int attempt = 0; attempt < 4; ++attempt) {
        socket.connectToServer(name);
        if (socket.waitForConnected(150)) {
            socket.write("show");
            if (socket.bytesToWrite()) socket.waitForBytesWritten(150);
            socket.disconnectFromServer();
            return true;
        }
        socket.abort();
        QThread::msleep(70);
    }
    return false;
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("STM32 Foot Controller"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/foot-controller.png")));
    const bool smoke = app.arguments().contains(QStringLiteral("--smoke-test"));
    if (smoke && app.windowIcon().pixmap(32).isNull()) return 2;
    const bool background = app.arguments().contains(QStringLiteral("--start-in-tray"));
    const QString instance = QStringLiteral("stm32-foot-controller-") +
        QString::fromLatin1(QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha256)
                                .toHex().left(16));
    QLockFile lock(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                       .filePath(instance + QStringLiteral(".lock")));
    lock.setStaleLockTime(0);
    const bool primary = !smoke && lock.tryLock();
    if (!smoke && !primary && lock.error() == QLockFile::LockFailedError) {
        return activateRunningWindow(instance, background) ? 0 : 1;
    }
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(QStringLiteral(
        "QWidget{background:#101d24;color:#dde9ec;font-size:14px;}"
        "QLabel#title{font-size:24px;font-weight:700;}"
        "QLabel#angles{font-size:18px;font-weight:600;color:#a5f4da;}"
        "QLabel#key{padding:7px;border-radius:6px;font-weight:700;}"
        "QGroupBox{border:1px solid #314750;border-radius:8px;margin-top:10px;padding:10px;}"
        "QGroupBox::title{subcontrol-origin:margin;left:10px;padding:0px 5px;}"
        "QPushButton,QComboBox,QDoubleSpinBox{background:#20323b;border:1px solid #3c545d;border-radius:5px;padding:5px;}"
        "QPushButton:hover{background:#2c4651;}"
        "QPushButton:disabled{color:#799099;background:#182932;}"
        "QPushButton#primary:enabled{background:#a5ecd5;color:#162c2d;font-weight:700;}"
        "QMenu{border:1px solid #34505d;padding:4px;}"
        "QMenu::item{padding:6px 20px 6px 22px;}"
        "QMenu::item:selected{background:#2c4651;}"
    ));
    Window window;
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (primary && server.listen(instance)) {
        QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
            while (auto *peer = server.nextPendingConnection()) {
                QObject::connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
                if (peer->state() == QLocalSocket::UnconnectedState) peer->deleteLater();
                else peer->disconnectFromServer();
                window.showFromTray();
            }
        });
    }
    if (!background || !window.canUseTray()) window.show();
    if (smoke) QTimer::singleShot(1200, &window, &Window::exitApplication);
    return app.exec();
}
