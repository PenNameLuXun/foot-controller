#include "button_icons.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <initializer_list>

namespace {
QPixmap drawIcon(UiIcon icon, QColor color, int size)
{
    QPixmap pixels(size, size);
    pixels.fill(Qt::transparent);
    QPainter p(&pixels);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const auto line = [&p](std::initializer_list<QPointF> points) {
        QPainterPath shape;
        shape.moveTo(*points.begin());
        for (auto it = points.begin() + 1; it != points.end(); ++it) shape.lineTo(*it);
        p.drawPath(shape);
    };
    switch (icon) {
    case UiIcon::Apply:
        line({ {4, 12}, {9, 17}, {20, 6} });
        break;
    case UiIcon::Save:
        line({ {4, 4}, {17, 4}, {20, 7}, {20, 20}, {4, 20}, {4, 4} });
        line({ {8, 4}, {8, 9}, {16, 9}, {16, 4} });
        p.drawRect(QRectF(8, 14, 8, 6));
        break;
    case UiIcon::Level:
        p.drawRoundedRect(QRectF(3, 8, 18, 8), 2, 2);
        p.drawEllipse(QPointF(12, 12), 2, 2);
        break;
    case UiIcon::Center:
        p.drawEllipse(QPointF(12, 12), 7, 7);
        p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
        p.drawLine(QPointF(12, 3), QPointF(12, 6));
        p.drawLine(QPointF(12, 18), QPointF(12, 21));
        p.drawLine(QPointF(3, 12), QPointF(6, 12));
        p.drawLine(QPointF(18, 12), QPointF(21, 12));
        break;
    case UiIcon::Defaults:
        p.drawArc(QRectF(4, 4, 16, 16), 20 * 16, -298 * 16);
        line({ {4, 5}, {4, 10}, {9, 10} });
        break;
    case UiIcon::Import:
    case UiIcon::Export:
        line({ {4, 15}, {4, 20}, {20, 20}, {20, 15} });
        if (icon == UiIcon::Import) {
            line({ {12, 4}, {12, 15} });
            line({ {8, 11}, {12, 15}, {16, 11} });
        } else {
            line({ {12, 15}, {12, 4} });
            line({ {8, 8}, {12, 4}, {16, 8} });
        }
        break;
    case UiIcon::Record:
        p.drawEllipse(QPointF(12, 12), 7.5, 7.5);
        p.setBrush(color);
        p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
        break;
    case UiIcon::Cancel:
        line({ {6, 6}, {18, 18} });
        line({ {18, 6}, {6, 18} });
        break;
    case UiIcon::KeyboardOn:
        p.drawRoundedRect(QRectF(3, 6, 18, 12), 2, 2);
        line({ {7, 10}, {8, 10} });
        line({ {11.5, 10}, {12.5, 10} });
        line({ {16, 10}, {17, 10} });
        line({ {8, 14}, {16, 14} });
        break;
    case UiIcon::KeyboardOff:
        line({ {5, 3}, {20, 20} });
        line({ {6, 6}, {4, 6}, {3, 7}, {3, 17}, {4, 18}, {15, 18} });
        line({ {10, 6}, {20, 6}, {21, 7}, {21, 15} });
        line({ {7, 13}, {11, 13} });
        break;
    case UiIcon::Open:
        p.drawRoundedRect(QRectF(4, 5, 16, 14), 1.5, 1.5);
        p.drawLine(QPointF(4, 9), QPointF(20, 9));
        break;
    case UiIcon::Quit:
        p.drawArc(QRectF(4, 4, 16, 16), 120 * 16, 300 * 16);
        line({ {12, 3}, {12, 12} });
        break;
    case UiIcon::Add:
        line({ {5, 12}, {19, 12} });
        line({ {12, 5}, {12, 19} });
        break;
    case UiIcon::Delete:
        line({ {4, 6}, {20, 6} });
        line({ {9, 6}, {9, 3}, {15, 3}, {15, 6} });
        line({ {6, 6}, {7, 20}, {17, 20}, {18, 6} });
        line({ {10, 10}, {10, 16} });
        line({ {14, 10}, {14, 16} });
        break;
    }
    return pixels;
}
}

QIcon uiIcon(UiIcon icon)
{
    QIcon result;
    const QColor normal(icon == UiIcon::Save ? "#223d43" : "#8ddccf");
    for (int size : { 18, 36, 54 }) {
        result.addPixmap(drawIcon(icon, normal, size));
        result.addPixmap(drawIcon(icon, QColor("#6b8992"), size), QIcon::Disabled);
        if (icon == UiIcon::Delete) result.addPixmap(drawIcon(icon, QColor("#ffe0e2"), size), QIcon::Active);
    }
    return result;
}
