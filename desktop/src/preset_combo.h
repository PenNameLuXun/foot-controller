#pragma once

#include <QComboBox>

class PresetCombo final : public QComboBox {
    Q_OBJECT

public:
    explicit PresetCombo(QWidget *parent = nullptr);
    void showPopup() override;

signals:
    void deleteRequested(const QString &id);

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class Delegate;
    Delegate *delegate_;
    QString pressedDeleteId_;
};
