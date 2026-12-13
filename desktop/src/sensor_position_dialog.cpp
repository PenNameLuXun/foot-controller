#include "sensor_position_dialog.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace {
class BoardPosition final : public QWidget {
public:
    BoardPosition(FootSensorPosition position, QLabel *readout)
        : forwards_(position.forward_percent), left_(position.left_percent), readout_(readout)
    {
        setMinimumSize(270, 270);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
        setAccessibleName(QStringLiteral("平衡板上的传感器位置，可用方向键调整"));
        updateReadout();
    }

    FootSensorPosition position() const
    {
        return { static_cast<int8_t>(forwards_), static_cast<int8_t>(left_), static_cast<uint8_t>(shape_),
                 static_cast<uint16_t>(forwardRadius_), static_cast<uint16_t>(leftRadius_) };
    }

    void center() { setPosition(0, 0); }

    void setOutline(int shape, int forwardRadius, int leftRadius)
    {
        shape_ = shape;
        forwardRadius_ = forwardRadius;
        leftRadius_ = leftRadius;
        setPosition(forwards_, left_);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF center = QRectF(rect()).center();
        const QSizeF radii = drawingRadii();
        const double rx = radii.width(), ry = radii.height();
        const QRectF disc(center.x() - rx, center.y() - ry, 2 * rx, 2 * ry);
        p.setPen(QPen(QColor(hasFocus() ? "#7da9af" : "#486572"), 1.5));
        p.setBrush(QColor("#172f39"));
        if (shape_ == FOOT_SHAPE_RECTANGLE) p.drawRect(disc);
        else p.drawEllipse(disc);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#385762"), 1, Qt::DashLine));
        if (shape_ == FOOT_SHAPE_RECTANGLE) p.drawRect(disc.adjusted(rx / 2, ry / 2, -rx / 2, -ry / 2));
        else p.drawEllipse(center, rx / 2, ry / 2);
        p.drawLine(QPointF(center.x() - rx, center.y()), QPointF(center.x() + rx, center.y()));
        p.drawLine(QPointF(center.x(), center.y() - ry), QPointF(center.x(), center.y() + ry));

        p.setPen(QColor("#bfe2e0"));
        p.drawText(QRectF(center.x() - 20, disc.top() - 25, 40, 22), Qt::AlignCenter, QStringLiteral("前"));
        p.drawText(QRectF(center.x() - 20, disc.bottom() + 3, 40, 22), Qt::AlignCenter, QStringLiteral("后"));
        p.drawText(QRectF(disc.left() - 28, center.y() - 11, 24, 22), Qt::AlignCenter, QStringLiteral("左"));
        p.drawText(QRectF(disc.right() + 4, center.y() - 11, 24, 22), Qt::AlignCenter, QStringLiteral("右"));

        const QPointF sensor = center - QPointF(left_ * rx / 100.0, forwards_ * ry / 100.0);
        p.setPen(QPen(QColor("#83c4bf"), 2));
        p.drawLine(center, sensor);
        p.drawEllipse(center, 4, 4);
        p.setPen(QPen(QColor("#15343a"), 2));
        p.setBrush(QColor("#a5ecd5"));
        p.drawEllipse(sensor, 8, 8);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) moveMarker(event->position());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton)) moveMarker(event->position());
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const int step = event->modifiers().testFlag(Qt::ShiftModifier) ? 5 : 1;
        switch (event->key()) {
        case Qt::Key_Up: setPosition(forwards_ + step, left_); break;
        case Qt::Key_Down: setPosition(forwards_ - step, left_); break;
        case Qt::Key_Left: setPosition(forwards_, left_ + step); break;
        case Qt::Key_Right: setPosition(forwards_, left_ - step); break;
        default: QWidget::keyPressEvent(event); break;
        }
    }

private:
    QSizeF drawingRadii() const
    {
        const int forward = forwardRadius_ ? forwardRadius_ : 80;
        const int left = leftRadius_ ? leftRadius_ : shape_ == FOOT_SHAPE_CIRCLE ? forward : 45;
        const double scale = qMin((width() / 2.0 - 32.0) / left, (height() / 2.0 - 32.0) / forward);
        return { left * scale, forward * scale };
    }

    void moveMarker(QPointF point)
    {
        const QPointF delta = QRectF(rect()).center() - point;
        const QSizeF radii = drawingRadii();
        setPosition(100.0 * delta.y() / radii.height(), 100.0 * delta.x() / radii.width());
    }

    void setPosition(double forwards, double left)
    {
        const double length = std::hypot(forwards, left);
        if (shape_ == FOOT_SHAPE_RECTANGLE) {
            forwards = qBound(-100.0, forwards, 100.0);
            left = qBound(-100.0, left, 100.0);
        } else if (length > 100.0) {
            forwards *= 100.0 / length;
            left *= 100.0 / length;
        }
        forwards_ = qRound(forwards);
        left_ = qRound(left);
        if (shape_ != FOOT_SHAPE_RECTANGLE && forwards_ * forwards_ + left_ * left_ > 10000) {
            forwards_ = static_cast<int>(forwards);
            left_ = static_cast<int>(left);
        }
        updateReadout();
        update();
    }

    void updateReadout()
    {
        readout_->setText(QStringLiteral("前后 %1%　左右 %2%\n距中心 %3 cm")
            .arg(forwards_).arg(left_).arg(forwardRadius_ && leftRadius_
                ? QString::number(std::hypot(forwards_ * forwardRadius_, left_ * leftRadius_) / 1000.0, 'f', 1)
                : QStringLiteral("—")));
    }

    int forwards_;
    int left_;
    int shape_ = FOOT_SHAPE_CIRCLE;
    int forwardRadius_ = 0;
    int leftRadius_ = 0;
    QLabel *readout_;
};
}

std::optional<FootSensorPosition> editSensorPosition(FootSensorPosition position, QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("传感器位置补偿"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *hint = new QLabel(QStringLiteral("从上方看，把圆点拖到传感器的实际位置。图的上方对应板的前方。"));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *readout = new QLabel;
    readout->setAlignment(Qt::AlignCenter);
    auto *board = new BoardPosition(position, readout);
    auto *fields = new QFormLayout;
    auto *shape = new QComboBox;
    shape->setAccessibleName(QStringLiteral("板形"));
    shape->addItems({QStringLiteral("圆形"), QStringLiteral("椭圆"), QStringLiteral("长方形")});
    shape->setCurrentIndex(position.shape);
    fields->addRow(QStringLiteral("板形"), shape);
    const auto sizeInput = [](uint16_t mm) {
        auto *box = new QDoubleSpinBox;
        const double unset = (FOOT_POSITION_MIN_RADIUS_MM - 1) / 10.0;
        box->setDecimals(1);
        box->setRange(unset, FOOT_POSITION_MAX_RADIUS_MM / 10.0);
        box->setSingleStep(0.1);
        box->setSuffix(QStringLiteral(" cm"));
        box->setSpecialValueText(QStringLiteral("填写实测尺寸的一半"));
        box->setValue(mm ? mm / 10.0 : unset);
        return box;
    };
    auto *forward = sizeInput(position.forward_radius_mm);
    auto *left = sizeInput(position.left_radius_mm);
    forward->setAccessibleName(QStringLiteral("前后半轴"));
    left->setAccessibleName(QStringLiteral("左右半轴"));
    auto *forwardLabel = new QLabel;
    fields->addRow(forwardLabel, forward);
    fields->addRow(QStringLiteral("左右尺寸的一半"), left);
    const auto sync = [=] {
        const bool circle = shape->currentIndex() == FOOT_SHAPE_CIRCLE;
        fields->setRowVisible(left, !circle);
        forwardLabel->setText(circle ? QStringLiteral("实测半径") : QStringLiteral("前后尺寸的一半"));
        const int first = forward->value() == forward->minimum() ? 0 : qRound(forward->value() * 10);
        const int second = left->value() == left->minimum() ? 0 : qRound(left->value() * 10);
        board->setOutline(shape->currentIndex(), first, circle ? first : second);
    };
    QObject::connect(shape, &QComboBox::currentIndexChanged, board, sync);
    QObject::connect(forward, &QDoubleSpinBox::valueChanged, board, sync);
    QObject::connect(left, &QDoubleSpinBox::valueChanged, board, sync);
    sync();
    layout->addLayout(fields);
    layout->addWidget(board, 1);
    layout->addWidget(readout);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确认"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    auto *reset = buttons->addButton(QStringLiteral("回到中心"), QDialogButtonBox::ResetRole);
    QObject::connect(reset, &QPushButton::clicked, board, [board] { board->center(); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto result = board->position();
        if ((!result.forward_radius_mm || !result.left_radius_mm) &&
            (result.shape != FOOT_SHAPE_CIRCLE || result.forward_percent || result.left_percent)) {
            hint->setText(QStringLiteral("请填写板的实测半径，或分别填写前后、左右尺寸的一半。"));
            (result.forward_radius_mm ? left : forward)->setFocus();
            return;
        }
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(430, 500);
    if (dialog.exec() != QDialog::Accepted) return std::nullopt;
    return board->position();
}
