#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include "foot_protocol.h"
#include <hidapi.h>

class HidWorker final : public QObject {
    Q_OBJECT
public:
    ~HidWorker() override;

public slots:
    void start();
    void submit(int command, const QByteArray &config, int flags);

signals:
    void linkChanged(bool connected, const QString &serial);
    void reportReceived(const QByteArray &report);
    void completed(int command, int result);

private:
    void poll();
    void closeDevice();
    bool reconnect();

    hid_device *device_ = nullptr;
    QElapsedTimer retry_;
    QElapsedTimer deadline_;
    int pending_ = 0;
    int sequence_ = 0;
};
