#include "hid_worker.h"
#include "key_capture.h"
#include "preset_combo.h"
#include "profile_library.h"
#include "sensor_position_dialog.h"
#include "startup_settings.h"
#include "device_startup_windows.h"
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
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <iterator>

namespace {
const auto defaultPresetName = QStringLiteral("默认");

#ifdef Q_OS_WIN
QSettings startupRegistry()
{
    return QSettings(QStringLiteral("HKEY_CURRENT_USER\\") + QString::fromWCharArray(FOOT_DEVICE_RUN_KEY),
                     QSettings::NativeFormat);
}
#endif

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

QVBoxLayout *settingsPage(QTabWidget *tabs, const QString &name)
{
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *page = new QWidget;
    auto *content = new QVBoxLayout(page);
    content->setContentsMargins(2, 15, 2, 4);
    content->setSpacing(14);
    scroll->setWidget(page);
    tabs->addTab(scroll, name);
    return content;
}

QVBoxLayout *settingsSection(QVBoxLayout *page, const QString &name)
{
    auto *section = new QVBoxLayout;
    section->setSpacing(7);
    auto *heading = new QLabel(name);
    heading->setObjectName(QStringLiteral("settingsSection"));
    section->addWidget(heading);
    page->addLayout(section);
    return section;
}

void addSettingField(QHBoxLayout *row, const QString &name, QWidget *field)
{
    auto *column = new QVBoxLayout;
    column->setSpacing(4);
    auto *label = new QLabel(name);
    label->setBuddy(field);
    label->setObjectName(QStringLiteral("settingsField"));
    column->addWidget(label);
    if (auto *input = qobject_cast<QDoubleSpinBox *>(field)) {
        auto *control = new QFrame;
        control->setObjectName(QStringLiteral("numberField"));
        auto *parts = new QHBoxLayout(control);
        parts->setContentsMargins(1, 1, 1, 1);
        parts->setSpacing(0);
        input->setButtonSymbols(QAbstractSpinBox::NoButtons);
        input->setObjectName(QStringLiteral("numberInput"));
        input->setMinimumHeight(32);
        parts->addWidget(input, 1);
        auto *decrease = new QPushButton(QStringLiteral("−"));
        auto *increase = new QPushButton(QStringLiteral("+"));
        decrease->setAccessibleName(QStringLiteral("减小%1").arg(name));
        increase->setAccessibleName(QStringLiteral("增大%1").arg(name));
        increase->setProperty("trailing", true);
        for (auto *button : { decrease, increase }) {
            button->setObjectName(QStringLiteral("numberStep"));
            button->setFixedSize(35, 32);
            button->setAutoRepeat(true);
            button->setFocusPolicy(Qt::ClickFocus);
            button->setToolTip(button->accessibleName());
            parts->addWidget(button);
        }
        QObject::connect(decrease, &QPushButton::clicked, input, &QDoubleSpinBox::stepDown);
        QObject::connect(increase, &QPushButton::clicked, input, &QDoubleSpinBox::stepUp);
        const auto updateSteps = [input, decrease, increase] {
            decrease->setEnabled(input->value() > input->minimum());
            increase->setEnabled(input->value() < input->maximum());
        };
        QObject::connect(input, &QDoubleSpinBox::valueChanged, control, updateSteps);
        updateSteps();
        column->addWidget(control);
    } else {
        field->setMinimumHeight(34);
        column->addWidget(field);
    }
    row->addLayout(column, 1);
}

void addSettingRow(QVBoxLayout *section, std::initializer_list<QWidget *> controls)
{
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    for (auto *control : controls) {
        control->setMinimumHeight(32);
        row->addWidget(control, 1);
    }
    section->addLayout(row);
}

QString directionName(unsigned index)
{
    static const std::array<QString, 4> names{ QStringLiteral("前"), QStringLiteral("左"),
                                               QStringLiteral("后"), QStringLiteral("右") };
    return names[index];
}

class Window final : public QMainWindow {
public:
    explicit Window(bool waitForDevice) : waitingForDevice_(waitForDevice)
    {
        setWindowTitle(QStringLiteral("STM32 Foot Controller"));
        setMinimumSize(760, 590);
        const QSize defaultSize(1080, 800);
        const QSize frameAllowance(32, 64);
        resize(defaultSize.boundedTo(screen()->availableGeometry().size() - frameAllowance));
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

        auto *presetBar = new QFrame;
        presetBar->setObjectName(QStringLiteral("presetBar"));
        auto *presetRow = new QHBoxLayout(presetBar);
        presetRow->setContentsMargins(10, 8, 10, 8);
        presetRow->setSpacing(7);
        auto *presetLabel = new QLabel(QStringLiteral("配置"));
        presetLabel->setObjectName(QStringLiteral("settingsSection"));
        presetRow->addWidget(presetLabel);
        newPreset_ = new QPushButton(uiIcon(UiIcon::Add), {});
        newPreset_->setAccessibleName(QStringLiteral("新建配置"));
        newPreset_->setToolTip(newPreset_->accessibleName());
        deletePreset_ = new QPushButton(QStringLiteral("−"));
        deletePreset_->setAccessibleName(QStringLiteral("删除当前配置"));
        deletePreset_->setToolTip(deletePreset_->accessibleName());
        for (auto *button : { newPreset_, deletePreset_ }) {
            button->setObjectName(QStringLiteral("presetStep"));
            button->setFixedSize(34, 34);
            button->setIconSize(QSize(18, 18));
        }
        presetCombo_ = new PresetCombo;
        presetCombo_->setObjectName(QStringLiteral("presetCombo"));
        presetCombo_->setAccessibleName(QStringLiteral("切换配置"));
        presetCombo_->setMinimumSize(156, 34);
        presetCombo_->setMaximumWidth(264);
        presetRow->addWidget(newPreset_);
        presetRow->addWidget(presetCombo_, 1);
        presetRow->addWidget(deletePreset_);
        updatePreset_ = new QPushButton(uiIcon(UiIcon::Apply), QStringLiteral("更新此配置"));
        auto *import = new QPushButton(uiIcon(UiIcon::Import), QStringLiteral("导入配置"));
        auto *exportFile = new QPushButton(uiIcon(UiIcon::Export), QStringLiteral("导出配置"));
        defaults_ = new QPushButton(uiIcon(UiIcon::Defaults), QStringLiteral("恢复默认设置"));
        presetRow->addWidget(updatePreset_);
        presetRow->addStretch();
        for (auto *button : { import, exportFile, defaults_ }) {
            button->setMinimumHeight(34);
            presetRow->addWidget(button);
        }
        updatePreset_->setMinimumHeight(34);
        layout->addWidget(presetBar);

        auto *columns = new QHBoxLayout;
        columns->setSpacing(16);
        auto *live = new QFrame;
        live->setObjectName(QStringLiteral("controlPanel"));
        auto *liveLayout = new QVBoxLayout(live);
        liveLayout->setContentsMargins(17, 15, 17, 14);
        auto *liveTitle = new QLabel(QStringLiteral("实时姿态"));
        liveTitle->setObjectName(QStringLiteral("panelTitle"));
        liveLayout->addWidget(liveTitle);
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

        auto *settings = new QFrame;
        settings->setObjectName(QStringLiteral("controlPanel"));
        auto *right = new QVBoxLayout(settings);
        right->setContentsMargins(17, 15, 17, 12);
        right->setSpacing(10);
        auto *settingsTitle = new QLabel(QStringLiteral("控制设置"));
        settingsTitle->setObjectName(QStringLiteral("panelTitle"));
        right->addWidget(settingsTitle);
        auto *tabs = new QTabWidget;
        tabs->setObjectName(QStringLiteral("settingsTabs"));
        tabs->setDocumentMode(true);
        tabs->tabBar()->setExpanding(true);
        tabs->tabBar()->setDrawBase(false);
        right->addWidget(tabs, 1);

        auto *motion = settingsPage(tabs, QStringLiteral("移动与键位"));
        auto *thresholds = settingsSection(motion, QStringLiteral("倾斜阈值"));
        engage_ = number(.5, 15, .1, 2, QStringLiteral(" °"));
        release_ = number(.01, 14.99, .1, 2, QStringLiteral(" °"));
        auto *thresholdRow = new QHBoxLayout;
        thresholdRow->setSpacing(10);
        addSettingField(thresholdRow, QStringLiteral("触发角"), engage_);
        addSettingField(thresholdRow, QStringLiteral("释放角"), release_);
        thresholds->addLayout(thresholdRow);

        auto *directions = settingsSection(motion, QStringLiteral("方向控制"));
        hysteresis_ = number(0, 15, .5, 2, QStringLiteral(" °"));
        rotation_ = new QComboBox;
        for (int quarterTurns = 0; quarterTurns <= 3; ++quarterTurns) {
            rotation_->addItem(QStringLiteral("%1°").arg(quarterTurns * 90), quarterTurns);
        }
        auto *directionRow = new QHBoxLayout;
        directionRow->setSpacing(10);
        addSettingField(directionRow, QStringLiteral("方向迟滞"), hysteresis_);
        addSettingField(directionRow, QStringLiteral("顺时针旋转"), rotation_);
        directions->addLayout(directionRow);

        auto *bindings = settingsSection(motion, QStringLiteral("录制基础键位"));
        auto *mapping = new QGridLayout;
        mapping->setSpacing(8);
        mapping->setColumnStretch(0, 1);
        mapping->setColumnStretch(1, 1);
        static constexpr unsigned positions[] = { 0, 2, 1, 3 };
        for (unsigned i = 0; i < recordButtons_.size(); ++i) {
            recordButtons_[i] = new QPushButton;
            recordButtons_[i]->setIcon(uiIcon(UiIcon::Record));
            recordButtons_[i]->setIconSize(QSize(18, 18));
            recordButtons_[i]->setMinimumHeight(32);
            connect(recordButtons_[i], &QPushButton::clicked, this, [this, i] { recordKey(i); });
            mapping->addWidget(recordButtons_[i], positions[i] / 2, positions[i] % 2);
        }
        bindings->addLayout(mapping);
        motion->addStretch();

        auto *sensor = settingsPage(tabs, QStringLiteral("传感器"));
        auto *installation = settingsSection(sensor, QStringLiteral("安装与角度"));
        auto *axes = new QHBoxLayout;
        axes->setSpacing(10);
        const std::array<QString, 3> axisNames{ QStringLiteral("前轴"), QStringLiteral("左轴"),
                                               QStringLiteral("上轴") };
        for (unsigned index = 0; index < axes_.size(); ++index) {
            auto &axis = axes_[index];
            axis = new QComboBox;
            for (int sign : {1, -1}) {
                for (int i = 1; i <= 3; ++i) {
                    axis->addItem(QString(sign == 1 ? "+" : "-") + QChar('X' + i - 1), sign * i);
                }
            }
            addSettingField(axes, axisNames[index], axis);
        }
        installation->addLayout(axes);
        auto *inversionLabel = new QLabel(QStringLiteral("角度反转"));
        inversionLabel->setObjectName(QStringLiteral("settingsField"));
        installation->addWidget(inversionLabel);
        pitchReverse_ = new QCheckBox(QStringLiteral("反转 Pitch"));
        rollReverse_ = new QCheckBox(QStringLiteral("反转 Roll"));
        for (auto *button : { pitchReverse_, rollReverse_ }) {
            button->setObjectName(QStringLiteral("axisToggle"));
        }
        addSettingRow(installation, { pitchReverse_, rollReverse_ });
        sensorPositionButton_ = new QPushButton(uiIcon(UiIcon::Center), QStringLiteral("传感器位置补偿"));
        addSettingRow(installation, { sensorPositionButton_ });

        auto *filter = settingsSection(sensor, QStringLiteral("姿态滤波"));
        auto *filterRow = new QHBoxLayout;
        alpha_ = number(0, .9995, .005, 4);
        addSettingField(filterRow, QStringLiteral("互补滤波系数"), alpha_);
        filter->addLayout(filterRow);

        auto *calibration = settingsSection(sensor, QStringLiteral("姿态校准"));
        level_ = new QPushButton(uiIcon(UiIcon::Level), QStringLiteral("校准水平"));
        zero_ = new QPushButton(uiIcon(UiIcon::Center), QStringLiteral("以当前姿态回零"));
        addSettingRow(calibration, { level_, zero_ });
        sensor->addStretch();

        auto *program = settingsPage(tabs, QStringLiteral("程序"));
        auto *deviceInfo = settingsSection(program, QStringLiteral("设备序列号"));
        deviceId_ = new QLabel(QStringLiteral("未连接"));
        deviceId_->setTextFormat(Qt::PlainText);
        deviceId_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        deviceInfo->addWidget(deviceId_);
        auto *options = settingsSection(program, QStringLiteral("运行方式"));
        monitor_ = new QCheckBox(QStringLiteral("仅监控"));
        options->addWidget(monitor_);
        auto *monitorHint = new QLabel(QStringLiteral("继续读取姿态，暂停键盘输出。"));
        monitorHint->setObjectName(QStringLiteral("settingsField"));
        options->addWidget(monitorHint);
#ifdef Q_OS_WIN
        startup_ = new QCheckBox(QStringLiteral("检测到设备时启动"));
        options->addSpacing(6);
        options->addWidget(startup_);
        auto *startupHint = new QLabel(QStringLiteral("开启后，在后台等待设备接入。"));
        startupHint->setObjectName(QStringLiteral("settingsField"));
        options->addWidget(startupHint);
#endif
        program->addStretch();

        auto *footerLine = new QFrame;
        footerLine->setObjectName(QStringLiteral("settingsDivider"));
        footerLine->setFixedHeight(1);
        right->addWidget(footerLine);
        profileStatus_ = new QLabel;
        profileStatus_->setObjectName(QStringLiteral("profileStatus"));
        right->addWidget(profileStatus_);
        apply_ = new QPushButton(uiIcon(UiIcon::Apply), QStringLiteral("应用设置"));
        save_ = new QPushButton(uiIcon(UiIcon::Save), QStringLiteral("保存到设备"));
        save_->setObjectName(QStringLiteral("primary"));
        addSettingRow(right, { apply_, save_ });
        message_ = new QLabel;
        message_->setObjectName(QStringLiteral("settingsMessage"));
        message_->setWordWrap(true);
        message_->setMinimumHeight(36);
        message_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        right->addWidget(message_);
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
                updateButtons();
            }
        });
        connect(monitor_, &QCheckBox::toggled, this, [this](bool enabled) {
            if (!loading_) send(FOOT_CMD_MONITOR, {}, enabled ? FOOT_STATUS_MONITOR : 0);
        });
        connect(import, &QPushButton::clicked, this, [this] { importProfile(); });
        connect(exportFile, &QPushButton::clicked, this, [this] { exportProfile(); });
        connect(newPreset_, &QPushButton::clicked, this, &Window::createPreset);
        connect(updatePreset_, &QPushButton::clicked, this, &Window::updatePreset);
        connect(deletePreset_, &QPushButton::clicked, this, [this] { deletePreset(selectedPreset_); });
        connect(sensorPositionButton_, &QPushButton::clicked, this, [this] {
            const auto next = editSensorPosition(sensorPosition_, this);
            if (!next || (next->forward_percent == sensorPosition_.forward_percent &&
                          next->left_percent == sensorPosition_.left_percent &&
                          next->shape == sensorPosition_.shape &&
                          next->forward_radius_mm == sensorPosition_.forward_radius_mm &&
                          next->left_radius_mm == sensorPosition_.left_radius_mm)) return;
            sensorPosition_ = *next;
            showSensorPosition();
            editing_ = true;
            updateButtons();
            if (!online_ || profileSupported(formProfile())) {
                message_->setText(QStringLiteral("位置已调整，点击应用设置生效。"));
            }
        });
        connect(presetCombo_, &PresetCombo::deleteRequested, this, &Window::deletePreset);
        connect(presetCombo_, &QComboBox::activated, this, [this](int index) {
            switchPreset(presetCombo_->itemData(index).toString());
        });
        connect(presetCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
            presetCombo_->setToolTip(presetCombo_->itemData(index, Qt::ToolTipRole).toString());
        });
        reloadPresets();

#ifdef Q_OS_WIN
        syncStartupCheckbox();
        connect(startup_, &QCheckBox::toggled, this, [this](bool enabled) {
            auto settings = startupRegistry();
            const auto exe = QCoreApplication::applicationFilePath();
            const auto listener = startup::listenerPath(exe);
            bool success = startup::setEnabled(settings, exe, enabled);
            if (success && enabled && !QProcess::startDetached(listener, {}, QCoreApplication::applicationDirPath())) {
                startup::setEnabled(settings, exe, false);
                success = false;
            }
            syncStartupCheckbox();
            message_->setText(!success ? QStringLiteral("无法更新设备接入启动设置。")
                : enabled ? QStringLiteral("已开启设备接入启动。") : QStringLiteral("已关闭设备接入启动。"));
        });
#endif

        setupTray();
        worker_ = new HidWorker;
        worker_->moveToThread(&thread_);
        connect(&thread_, &QThread::started, worker_, &HidWorker::start);
        connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
        connect(worker_, &HidWorker::linkChanged, this, [this](bool connected, const QString &serial) {
            online_ = connected;
            connection_->setText(online_ ? QStringLiteral("USB 已连接") : QStringLiteral("等待 USB 配置接口"));
            connection_->setToolTip(serial);
            deviceId_->setText(!online_ ? QStringLiteral("未连接") : serial.isEmpty() ? QStringLiteral("设备未提供序列号") : serial);
            if (waitingForDevice_ && online_) showFromTray();
            if (!online_) {
                calibrationPending_ = false;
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
        if (waitingForDevice_) {
            QTimer::singleShot(5000, this, [this] { if (waitingForDevice_) QCoreApplication::quit(); });
        }
    }

    ~Window() override { thread_.quit(); thread_.wait(); }

    bool canUseTray() const
    {
        return tray_ && QSystemTrayIcon::isSystemTrayAvailable();
    }

    void showFromTray()
    {
        if (waitingForDevice_) {
            waitingForDevice_ = false;
            tray_->show();
        }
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
    void syncStartupCheckbox()
    {
        auto settings = startupRegistry();
        const auto state = startup::state(settings, QCoreApplication::applicationFilePath());
        const bool available = QFileInfo::exists(startup::listenerPath(QCoreApplication::applicationFilePath()));
        const QSignalBlocker blocker(startup_);
        startup_->setChecked(state != startup::State::Disabled);
        startup_->setEnabled(available || state != startup::State::Disabled);
        startup_->setToolTip(!available ? QStringLiteral("请使用带设备监听程序的完整便携包。")
            : state == startup::State::OtherPath ? QStringLiteral("监听程序指向另一个目录。取消勾选后重新开启可更新路径。")
            : QStringLiteral("设备接入时开启主窗口"));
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
        if (!waitingForDevice_) tray_->show();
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
        p.sensor_position = sensorPosition_;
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
        sensorPosition_ = p.sensor_position;
        showSensorPosition();
        for (int i = 0; i < 3; ++i) axes_[i]->setCurrentIndex(axes_[i]->findData(p.axes[i]));
        std::copy_n(p.keys, boundKeys_.size(), boundKeys_.begin());
        showBindings();
        loading_ = false;
    }

    void showSensorPosition()
    {
        const auto position = sensorPosition_;
        const auto shape = position.shape == FOOT_SHAPE_RECTANGLE ? QStringLiteral("长方形")
                         : position.shape == FOOT_SHAPE_ELLIPSE ? QStringLiteral("椭圆") : QStringLiteral("圆形");
        const double offset_cm = std::hypot(position.forward_percent * position.forward_radius_mm,
                                            position.left_percent * position.left_radius_mm) / 1000.0;
        sensorPositionButton_->setText(offset_cm == 0 ? QStringLiteral("传感器位置补偿 · %1居中").arg(shape)
            : QStringLiteral("传感器位置补偿 · %1偏心 %2 cm").arg(shape).arg(offset_cm, 0, 'f', 1));
    }

    void showBindings()
    {
        for (unsigned i = 0; i < boundKeys_.size(); ++i) {
            const auto direction = directionName(i);
            const auto binding = keyUsageName(boundKeys_[i]);
            recordButtons_[i]->setText(QStringLiteral("%1  ·  %2").arg(direction, binding));
            recordButtons_[i]->setToolTip(QStringLiteral("录制%1方向键，当前为 %2").arg(direction, binding));
        }
    }

    void recordKey(unsigned direction)
    {
        KeyCaptureDialog dialog(directionName(direction), this);
        if (dialog.exec() != QDialog::Accepted || dialog.usage() == boundKeys_[direction]) return;

        const auto next = static_cast<uint8_t>(dialog.usage());
        const auto previous = std::find(boundKeys_.begin(), boundKeys_.end(), next);
        if (previous != boundKeys_.end()) {
            const auto other = std::distance(boundKeys_.begin(), previous);
            std::swap(*previous, boundKeys_[direction]);
            message_->setText(QStringLiteral("已交换 %1 和 %2 的键位。")
                                  .arg(directionName(direction), directionName(static_cast<unsigned>(other))));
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
        updateProfileStatus();
        const bool active = online_ && !pending_;
        apply_->setEnabled(active && editing_);
        save_->setEnabled(active);
        level_->setEnabled(active);
        zero_->setEnabled(active);
        monitor_->setEnabled(active);
        sensorPositionButton_->setEnabled(!pending_);
        sensorPositionButton_->setToolTip(online_ && !sensorPositionSupported_
            ? QStringLiteral("当前固件不支持位置补偿，可先编辑并保存本机配置。") : QString{});
        presetCombo_->setEnabled(!pending_);
        const auto *selected = preset(selectedPreset_);
        newPreset_->setEnabled(!pending_);
        updatePreset_->setEnabled(!pending_ && selected);
        deletePreset_->setEnabled(!pending_ && selected);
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

    const profiles::Entry *preset(const QString &id) const
    {
        const auto match = std::find_if(presets_.cbegin(), presets_.cend(),
                                        [&id](const auto &entry) { return entry.id == id; });
        return match == presets_.cend() ? nullptr : &*match;
    }

    static QSettings localProfileSettings()
    {
        return QSettings(QSettings::IniFormat, QSettings::UserScope,
                         QStringLiteral("STM32 Foot Controller"), QStringLiteral("Profiles"));
    }

    void reloadPresets()
    {
        auto settings = localProfileSettings();
        presets_ = profiles::load(settings);
        presetCombo_->clear();
        presetCombo_->addItem(defaultPresetName, QString());
        presetCombo_->setItemData(0, QStringLiteral("载入设备最近上报的设置"), Qt::ToolTipRole);
        for (const auto &entry : presets_) {
            presetCombo_->addItem(entry.name, entry.id);
            presetCombo_->setItemData(presetCombo_->count() - 1, entry.name, Qt::ToolTipRole);
        }
        const int selected = qMax(0, presetCombo_->findData(selectedPreset_));
        selectedPreset_ = presetCombo_->itemData(selected).toString();
        presetCombo_->setCurrentIndex(selected);
        presetCombo_->setToolTip(presetCombo_->itemData(selected, Qt::ToolTipRole).toString());
        updateButtons();
    }

    bool reportPresetResult(profiles::Result result)
    {
        using profiles::Result;
        if (result == Result::Ok) return true;
        switch (result) {
        case Result::InvalidName:
            message_->setText(QStringLiteral("配置名称须为 1 至 48 个字符。"));
            break;
        case Result::InvalidProfile:
            message_->setText(QStringLiteral("当前设置无效，无法存为配置。"));
            break;
        case Result::AlreadyExists:
            message_->setText(QStringLiteral("同名配置已存在。请选择其他名称。"));
            break;
        case Result::Missing:
            message_->setText(QStringLiteral("找不到选中的本机配置。"));
            reloadPresets();
            break;
        default:
            message_->setText(QStringLiteral("无法写入本机配置。"));
            break;
        }
        return false;
    }

    void createPreset()
    {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, QStringLiteral("新建配置"),
                                               QStringLiteral("配置名称"), QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted) return;
        if (name == defaultPresetName) {
            message_->setText(QStringLiteral("请选择其他配置名称。"));
            return;
        }
        auto settings = localProfileSettings();
        if (reportPresetResult(profiles::create(settings, name, formProfile()))) {
            selectedPreset_ = profiles::idForName(name);
            reloadPresets();
            message_->setText(QStringLiteral("已将当前表单保存为「%1」。").arg(name));
        }
    }

    void updatePreset()
    {
        if (const auto *entry = preset(selectedPreset_)) {
            const auto name = entry->name;
            auto settings = localProfileSettings();
            if (reportPresetResult(profiles::update(settings, selectedPreset_, formProfile()))) {
                reloadPresets();
                message_->setText(QStringLiteral("已更新本机配置「%1」。").arg(name));
            }
        }
    }

    void deletePreset(const QString &id)
    {
        const auto *entry = preset(id);
        if (pending_ || !entry) return;
        const auto name = entry->name;
        QMessageBox dialog(QMessageBox::Question, QStringLiteral("删除配置"),
                           QStringLiteral("删除本机配置「%1」？当前表单和设备设置会保留。").arg(name),
                           QMessageBox::NoButton, this);
        dialog.setTextFormat(Qt::PlainText);
        auto *remove = dialog.addButton(QStringLiteral("删除"), QMessageBox::DestructiveRole);
        auto *cancel = dialog.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
        dialog.setDefaultButton(cancel);
        dialog.setEscapeButton(cancel);
        dialog.exec();
        if (dialog.clickedButton() != remove) return;

        auto settings = localProfileSettings();
        if (reportPresetResult(profiles::remove(settings, id))) {
            reloadPresets();
            message_->setText(QStringLiteral("已删除本机配置「%1」。").arg(name));
        }
    }

    void switchPreset(const QString &id)
    {
        if (pending_) return;
        const auto *target = preset(id);
        const auto *current = preset(selectedPreset_);
        const auto draft = profiles::encode(formProfile());
        const auto running = profiles::encode(deviceProfile_);
        if (id == selectedPreset_ && (!target || (draft == running &&
                                                   running == profiles::encode(target->profile)))) return;
        const bool unstored = editing_ && draft != running &&
                              (!current || draft != profiles::encode(current->profile));
        if (unstored) {
            QMessageBox dialog(QMessageBox::Question, QStringLiteral("切换配置"),
                               QStringLiteral("当前表单有未保存的改动。切换会替换这些改动。"),
                               QMessageBox::NoButton, this);
            auto *confirm = dialog.addButton(QStringLiteral("切换配置"), QMessageBox::AcceptRole);
            auto *cancel = dialog.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
            dialog.setDefaultButton(cancel);
            dialog.exec();
            if (dialog.clickedButton() != confirm) {
                presetCombo_->setCurrentIndex(presetCombo_->findData(selectedPreset_));
                return;
            }
        }

        selectedPreset_ = id;
        if (!target) {
            setProfile(deviceProfile_);
            editing_ = false;
            message_->setText(QStringLiteral("已载入设备最近上报的设置。"));
            updateButtons();
            return;
        }

        setProfile(target->profile);
        editing_ = profiles::encode(target->profile) != profiles::encode(deviceProfile_);
        updateButtons();
        if (!online_) {
            editing_ = true;
            message_->setText(QStringLiteral("已载入「%1」，接上设备后可应用。").arg(target->name));
            updateButtons();
        } else if (editing_) {
            if (!profileSupported(target->profile)) return;
            switchingPreset_ = target->name;
            sendProfile(target->profile);
        } else {
            message_->setText(QStringLiteral("设备已在使用「%1」的设置。").arg(target->name));
        }
    }

    void updateProfileStatus()
    {
        const auto status = editing_ ? QStringLiteral("有未应用的改动")
            : !online_ ? QStringLiteral("等待设备连接")
            : deviceDirty_ ? QStringLiteral("已应用到设备 · 尚未保存")
            : deviceSaved_ ? QStringLiteral("与设备已保存设置一致")
                           : QStringLiteral("当前使用设备默认设置");
        if (profileStatus_->text() != status) {
            profileStatus_->setText(status);
            profileStatus_->setStyleSheet((editing_ || (online_ && deviceDirty_))
                ? QStringLiteral("color:#edcc99;") : QString{});
        }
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
        if (!profileSupported(p)) return;
        if (!foot_profile_valid(&p)) {
            message_->setText(QStringLiteral("请检查释放角小于触发角、安装轴为右手坐标系、四个键互不重复。"));
            return;
        }
        saveAfterApply_ = save;
        sendProfile(p);
    }

    bool profileSupported(const FootProfile &profile)
    {
        if (profile.rotation && !rotationSupported_) {
            message_->setText(QStringLiteral("设备固件需要升级才能应用方向旋转。"));
            return false;
        }
        const auto position = profile.sensor_position;
        if (!sensorPositionSupported_ && position.forward_radius_mm) {
            message_->setText(QStringLiteral("设备固件需要升级才能应用传感器位置补偿。"));
            return false;
        }
        if (!sensorShapeSupported_ && !foot_position_legacy_compatible(position)) {
            message_->setText(QStringLiteral("设备固件需要升级才能应用此板形或尺寸。"));
            return false;
        }
        return true;
    }

    void sendProfile(const FootProfile &profile)
    {
        send(FOOT_CMD_APPLY, profiles::encode(profile));
    }

    void complete(int cmd, int result)
    {
        pending_ = false;
        const bool saveNext = saveAfterApply_ && cmd == FOOT_CMD_APPLY && result == FOOT_RESULT_OK;
        const bool toggled = togglingOutput_ && cmd == FOOT_CMD_APPLY;
        const auto switched = switchingPreset_;
        switchingPreset_.clear();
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
            } else if (cmd == FOOT_CMD_APPLY && !switched.isEmpty()) {
                message_->setText(QStringLiteral("已将「%1」应用到设备。").arg(switched));
            } else if (cmd == FOOT_CMD_LEVEL || cmd == FOOT_CMD_NEUTRAL) {
                calibrationPending_ = true;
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
        const auto profile = foot_profile_from_report(r);
        if (!foot_profile_valid(&profile)) return;
        bool supportsRotation = (r[FOOT_R_CAPABILITIES] & FOOT_CAP_ROTATION) != 0;
        bool supportsPosition = (r[FOOT_R_CAPABILITIES] & FOOT_CAP_SENSOR_POSITION) != 0;
        bool supportsShape = (r[FOOT_R_CAPABILITIES] & FOOT_CAP_SENSOR_SHAPE) != 0;
        if (supportsRotation != rotationSupported_ || supportsPosition != sensorPositionSupported_ ||
            supportsShape != sensorShapeSupported_) {
            rotationSupported_ = supportsRotation;
            sensorPositionSupported_ = supportsPosition;
            sensorShapeSupported_ = supportsShape;
            updateButtons();
        }
        deviceProfile_ = profile;
        if (keyboardToggle_->text() != (profile.output_enabled ? QStringLiteral("禁用键盘")
                                                              : QStringLiteral("启用键盘"))) {
            updateButtons();
        }
        if (!editing_ && !pending_) setProfile(profile);
        const int flags = r[FOOT_R_FLAGS];
        deviceDirty_ = (flags & FOOT_STATUS_DIRTY) != 0;
        deviceSaved_ = (flags & FOOT_STATUS_FLASH_SAVED) != 0;
        updateProfileStatus();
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
        if (calibrationPending_ && valid) {
            calibrationPending_ = false;
            message_->setText(QStringLiteral("校准完成。可保存当前零点。"));
        }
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
            { "sensor_position", QJsonObject{ { "forward_percent", p.sensor_position.forward_percent },
                                              { "left_percent", p.sensor_position.left_percent },
                                              { "shape", p.sensor_position.shape },
                                              { "forward_radius_mm", p.sensor_position.forward_radius_mm },
                                              { "left_radius_mm", p.sensor_position.left_radius_mm } } },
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
            if (json.contains("sensor_position")) {
                const auto position = json.value("sensor_position").toObject();
                p.sensor_position.forward_percent = getInt(position.value("forward_percent"), -100, 100, valid);
                p.sensor_position.left_percent = getInt(position.value("left_percent"), -100, 100, valid);
                if (position.contains("shape")) {
                    p.sensor_position.shape = getInt(position.value("shape"), 0, FOOT_SHAPE_RECTANGLE, valid);
                    p.sensor_position.forward_radius_mm = getInt(position.value("forward_radius_mm"), 0,
                                                                 FOOT_POSITION_MAX_RADIUS_MM, valid);
                    p.sensor_position.left_radius_mm = getInt(position.value("left_radius_mm"), 0,
                                                              FOOT_POSITION_MAX_RADIUS_MM, valid);
                } else {
                    const int diameter = getInt(position.value("diameter_cm"), 0, FOOT_POSITION_MAX_DIAMETER_CM, valid);
                    valid = valid && (diameter == 0 || diameter >= FOOT_POSITION_MIN_DIAMETER_CM);
                    p.sensor_position.forward_radius_mm = p.sensor_position.left_radius_mm = diameter * 5;
                }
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
           *gyro_ = nullptr, *message_ = nullptr, *profileStatus_ = nullptr;
    QDoubleSpinBox *engage_ = nullptr, *release_ = nullptr, *alpha_ = nullptr, *hysteresis_ = nullptr;
    QCheckBox *monitor_ = nullptr, *pitchReverse_ = nullptr, *rollReverse_ = nullptr;
#ifdef Q_OS_WIN
    QCheckBox *startup_ = nullptr;
#endif
    QSystemTrayIcon *tray_ = nullptr;
    QAction *trayKeyboardToggle_ = nullptr;
    QComboBox *rotation_ = nullptr;
    PresetCombo *presetCombo_ = nullptr;
    QPushButton *newPreset_ = nullptr, *updatePreset_ = nullptr, *deletePreset_ = nullptr;
    QPushButton *sensorPositionButton_ = nullptr;
    FootSensorPosition sensorPosition_{};
    QPushButton *apply_ = nullptr, *save_ = nullptr, *defaults_ = nullptr, *level_ = nullptr,
                *zero_ = nullptr, *keyboardToggle_ = nullptr;
    std::array<QLabel *, 4> keyLabels_{};
    std::array<QPushButton *, 4> recordButtons_{};
    std::array<uint8_t, 4> boundKeys_{};
    std::array<QComboBox *, 3> axes_{};
    FootProfile deviceProfile_ = foot_profile_default();
    QList<profiles::Entry> presets_;
    QString selectedPreset_;
    QString switchingPreset_;
    bool loading_ = false, online_ = false, editing_ = false, pending_ = false, saveAfterApply_ = false;
    bool rotationSupported_ = false;
    bool sensorPositionSupported_ = false;
    bool sensorShapeSupported_ = false;
    bool draftOutputEnabled_ = true, togglingOutput_ = false;
    bool exiting_ = false;
    bool waitingForDevice_ = false;
    QLabel *deviceId_ = nullptr;
    bool deviceDirty_ = false, deviceSaved_ = false, calibrationPending_ = false;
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
    const bool legacyLogin = app.arguments().contains(QStringLiteral("--start-in-tray"));
    const bool deviceStart = app.arguments().contains(QString::fromWCharArray(FOOT_DEVICE_START_ARGUMENT));
#ifdef Q_OS_WIN
    if (!smoke) {
        auto settings = startupRegistry();
        startup::removeLegacyLogin(settings);
    }
#endif
    if (legacyLogin) return 0;
    const auto appLocation = QDir(QCoreApplication::applicationDirPath()).canonicalPath();
    const auto instanceKey = (QDir::homePath() + QChar('|') + appLocation).toCaseFolded();
    const QString instance = QStringLiteral("stm32-foot-controller-") +
        QString::fromLatin1(QCryptographicHash::hash(instanceKey.toUtf8(), QCryptographicHash::Sha256)
                                .toHex().left(16));
    QLockFile lock(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                       .filePath(instance + QStringLiteral(".lock")));
    lock.setStaleLockTime(0);
    const bool primary = !smoke && lock.tryLock();
    if (!smoke && !primary && lock.error() == QLockFile::LockFailedError) {
        return activateRunningWindow(instance, deviceStart) ? 0 : 1;
    }
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(QStringLiteral(
        "QWidget{background:#101d24;color:#dde9ec;font-size:14px;}"
        "QLabel#title{font-size:24px;font-weight:700;}"
        "QLabel#angles{font-size:18px;font-weight:600;color:#a5f4da;}"
        "QLabel#key{padding:7px;border-radius:6px;font-weight:700;}"
        "QFrame#controlPanel{border:1px solid #314750;border-radius:9px;}"
        "QLabel#panelTitle{font-size:17px;font-weight:700;}"
        "QLabel#settingsSection{font-size:14px;font-weight:700;color:#bfe2e0;}"
        "QFrame#presetBar{background:#142730;border:1px solid #314750;border-radius:7px;}"
        "QPushButton#presetStep{font-size:20px;font-weight:700;padding:0;}"
        "QLabel#settingsField,QLabel#profileStatus,QLabel#settingsMessage{font-size:13px;color:#acc1c8;}"
        "QFrame#settingsDivider{background:#314750;border:0;}"
        "QTabWidget#settingsTabs::pane{border:0;}"
        "QTabBar{background:#162b34;}"
        "QTabBar::tab{color:#b8ced4;background:#162b34;border:0;border-bottom:3px solid #385762;"
            "border-top:1px solid #2d4854;margin:0;padding:9px 12px;}"
        "QTabBar::tab:first{border-top-left-radius:7px;}"
        "QTabBar::tab:last{border-top-right-radius:7px;}"
        "QTabBar::tab:hover{background:#203a44;color:#ecf7f7;}"
        "QTabBar::tab:selected{color:#d3fff2;background:#25504d;border-bottom-color:#9ef2d9;font-weight:700;}"
        "QScrollArea{border:0;}"
        "QScrollBar:vertical{width:9px;background:#14242d;margin:0;border-radius:4px;}"
        "QScrollBar::handle:vertical{background:#42606b;min-height:24px;border-radius:4px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"
        "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}"
        "QPushButton{background:#20323b;border:1px solid #3c545d;border-radius:5px;padding:5px;}"
        "QPushButton:hover{background:#2c4651;}"
        "QPushButton:disabled{color:#799099;background:#182932;}"
        "QFrame#numberField{background:#20343e;border:1px solid #486572;border-radius:6px;}"
        "QDoubleSpinBox#numberInput{background:#20343e;border:0;border-radius:4px;padding:2px 7px;}"
        "QDoubleSpinBox#numberInput:focus{background:#2a4851;}"
        "QPushButton#numberStep{background:#294650;color:#e0fff5;border:0;border-left:1px solid #466270;"
            "border-radius:0;padding:0;font-size:19px;font-weight:700;}"
        "QPushButton#numberStep[trailing=\"true\"]{border-top-right-radius:5px;border-bottom-right-radius:5px;}"
        "QPushButton#numberStep:hover{background:#385b64;}"
        "QPushButton#numberStep:pressed{background:#527a7a;}"
        "QPushButton#numberStep:disabled{background:#223740;color:#7e9aa4;}"
        "QComboBox{background:#20343e;color:#e0edf0;border:1px solid #486572;border-radius:6px;padding:4px 42px 4px 8px;}"
        "QComboBox#presetCombo{combobox-popup:0;}"
        "QComboBox:hover,QComboBox:focus{border-color:#79a49f;}"
        "QComboBox:disabled{background:#182b33;color:#8299a3;border-color:#38525e;}"
        "QComboBox::drop-down{subcontrol-origin:padding;subcontrol-position:top right;width:34px;"
            "border-left:1px solid #466270;border-top-right-radius:5px;border-bottom-right-radius:5px;"
            "background:#294650;}"
        "QComboBox::drop-down:hover,QComboBox::drop-down:on{background:#385b64;}"
        "QComboBox::down-arrow{image:url(:/icons/chevron-down.png);width:13px;height:9px;}"
        "QComboBox QAbstractItemView{background:#213741;color:#e4f2f2;border:1px solid #486572;"
            "selection-background-color:#31605e;selection-color:#f1fff9;outline:0;}"
        "QComboBox#presetCombo QAbstractItemView{border:0;}"
        "QCheckBox{spacing:9px;min-height:26px;}"
        "QCheckBox::indicator{width:17px;height:17px;background:#152c35;border:1px solid #789ba7;border-radius:4px;}"
        "QCheckBox::indicator:hover{border-color:#b4e9dd;}"
        "QCheckBox::indicator:checked{background:#a5ecd5;border-color:#a5ecd5;image:url(:/icons/checkbox-tick.png);}"
        "QCheckBox::indicator:disabled{background:#20343d;border-color:#4c6570;}"
        "QCheckBox::indicator:checked:disabled{background:#6a9c92;}"
        "QCheckBox#axisToggle{background:#20343e;border:1px solid #486572;border-radius:6px;padding:4px 9px;}"
        "QCheckBox#axisToggle:hover{border-color:#79a49f;}"
        "QCheckBox#axisToggle:checked{background:#254746;color:#c5f6e8;border-color:#5f9c91;font-weight:600;}"
        "QPushButton#primary:enabled{background:#a5ecd5;color:#162c2d;font-weight:700;}"
        "QMenu{border:1px solid #34505d;padding:4px;}"
        "QMenu::item{padding:6px 20px 6px 22px;}"
        "QMenu::item:selected{background:#2c4651;}"
    ));
    Window window(deviceStart);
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
    if (!deviceStart) window.show();
    if (smoke) QTimer::singleShot(1200, &window, &Window::exitApplication);
    return app.exec();
}
