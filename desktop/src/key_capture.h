#pragma once

#include <QDialog>
#include <QString>

class QKeyEvent;
class QLabel;

QString keyUsageName(int usage);
int capturedKeyUsage(const QKeyEvent &event);

class KeyCaptureDialog final : public QDialog {
public:
    explicit KeyCaptureDialog(const QString &direction, QWidget *parent = nullptr);
    int usage() const { return acceptedUsage_; }

protected:
    bool event(QEvent *event) override;

private:
    QLabel *prompt_ = nullptr;
    int pendingUsage_ = 0;
    int acceptedUsage_ = 0;
    int key_ = 0;
    quint32 scan_ = 0;
};
