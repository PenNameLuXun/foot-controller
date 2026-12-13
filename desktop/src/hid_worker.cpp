#include "hid_worker.h"

#include <QTimer>

#include <algorithm>
#include <array>

HidWorker::~HidWorker()
{
    if (device_) {
        hid_close(device_);
    }
    hid_exit();
}

void HidWorker::start()
{
    hid_init();
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &HidWorker::poll);
    timer->start(75);
}

void HidWorker::closeDevice()
{
    if (device_) {
        hid_close(device_);
        device_ = nullptr;
        emit linkChanged(false, {});
    }
    if (pending_) {
        int command = pending_;
        pending_ = 0;
        emit completed(command, -1);
    }
}

bool HidWorker::reconnect()
{
    if (retry_.isValid() && retry_.elapsed() < 750) {
        return false;
    }
    retry_.start();
    hid_device_info *devices = hid_enumerate(FOOT_USB_VID, FOOT_USB_PID);
    QString serial;
    for (auto *info = devices; info; info = info->next) {
        if (info->usage_page != FOOT_HID_USAGE_PAGE || info->usage != FOOT_HID_USAGE) {
            continue;
        }
        device_ = hid_open_path(info->path);
        if (device_) {
            if (info->serial_number) serial = QString::fromWCharArray(info->serial_number);
            if (serial.isEmpty()) {
                wchar_t value[128]{};
                if (hid_get_serial_number_string(device_, value, sizeof(value) / sizeof(value[0])) == 0) {
                    serial = QString::fromWCharArray(value);
                }
            }
            break;
        }
    }
    hid_free_enumeration(devices);
    if (device_) {
        emit linkChanged(true, serial);
    }
    return device_ != nullptr;
}

void HidWorker::poll()
{
    if (!device_ && !reconnect()) {
        return;
    }
    std::array<unsigned char, FOOT_REPORT_LEN> report{};
    report[FOOT_R_ID] = FOOT_REPORT_ID;
    if (hid_get_feature_report(device_, report.data(), report.size()) != FOOT_REPORT_LEN ||
        report[FOOT_R_ID] != FOOT_REPORT_ID || report[FOOT_R_VERSION] != FOOT_PROTOCOL_VERSION) {
        closeDevice();
        return;
    }
    emit reportReceived(QByteArray(reinterpret_cast<const char *>(report.data()), report.size()));
    if (pending_) {
        if (report[FOOT_R_SEQUENCE] == sequence_ && report[FOOT_R_ACK_COMMAND] == pending_ &&
            !(pending_ == FOOT_CMD_SAVE && report[FOOT_R_STATUS] == FOOT_RESULT_BUSY)) {
            int command = pending_;
            pending_ = 0;
            emit completed(command, report[FOOT_R_STATUS]);
        } else if (deadline_.elapsed() > 2500) {
            int command = pending_;
            pending_ = 0;
            emit completed(command, -2);
        }
    } else {
        sequence_ = report[FOOT_R_SEQUENCE];
    }
}

void HidWorker::submit(int command, const QByteArray &config, int flags)
{
    if (!device_ || pending_) {
        emit completed(command, device_ ? FOOT_RESULT_BUSY : -1);
        return;
    }
    sequence_ = sequence_ % 255 + 1;
    std::array<unsigned char, FOOT_REPORT_LEN> report{};
    report[FOOT_R_ID] = FOOT_REPORT_ID;
    report[FOOT_R_VERSION] = FOOT_PROTOCOL_VERSION;
    report[FOOT_R_COMMAND] = static_cast<unsigned char>(command);
    report[FOOT_R_SEQUENCE] = static_cast<unsigned char>(sequence_);
    report[FOOT_R_FLAGS] = static_cast<unsigned char>(flags);
    if (config.size() == FOOT_CONFIG_LEN) {
        report[FOOT_R_CAPABILITIES] = FOOT_CAP_SENSOR_SHAPE;
        const auto extension = config.cbegin() + FOOT_CONFIG_LEGACY_LEN;
        std::copy(config.cbegin(), extension, report.begin() + FOOT_R_CONFIG);
        std::copy(extension, config.cend(), report.begin() + FOOT_R_CONFIG_EXT);
    }
    if (hid_send_feature_report(device_, report.data(), report.size()) != FOOT_REPORT_LEN) {
        emit completed(command, -1);
        closeDevice();
        return;
    }
    pending_ = command;
    deadline_.start();
}
