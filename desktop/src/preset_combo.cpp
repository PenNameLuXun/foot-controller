#include "preset_combo.h"
#include "button_icons.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QLayout>
#include <QListView>
#include <QMouseEvent>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QStylePainter>
#include <QToolTip>

namespace {
constexpr int actionSize = 28;
constexpr int actionInset = 5;

QRect deleteRect(const QRect &row)
{
    return QRect(row.right() - actionInset - actionSize + 1, row.center().y() - actionSize / 2,
                 actionSize, actionSize);
}

class PresetPopupView final : public QListView {
public:
    void scrollTo(const QModelIndex &index, ScrollHint hint) override
    {
        // Qt also calls EnsureVisible as the mouse changes the highlighted row.
        // A row already on screen does not need to move under the pointer.
        if (hint == EnsureVisible && viewport()->rect().intersects(visualRect(index))) return;
        QListView::scrollTo(index, hint);
    }
};
}

class PresetCombo::Delegate final : public QStyledItemDelegate {
public:
    explicit Delegate(QAbstractItemView *view) : QStyledItemDelegate(view), view_(view) {}

    void setHoveredDelete(const QModelIndex &index)
    {
        if (hoveredDelete_ == index) return;
        auto *viewport = view_->viewport();
        viewport->update(view_->visualRect(hoveredDelete_));
        hoveredDelete_ = index;
        if (index.isValid()) {
            viewport->setCursor(Qt::PointingHandCursor);
            viewport->update(view_->visualRect(index));
        } else {
            viewport->unsetCursor();
        }
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(qMax(size.height(), actionSize + 6));
        return size;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto row = option;
        initStyleOption(&row, index);
        const bool removable = !index.data(Qt::UserRole).toString().isEmpty();
        if (removable) {
            const auto action = deleteRect(row.rect);
            row.text = row.fontMetrics.elidedText(row.text, Qt::ElideRight,
                                                 action.left() - row.rect.left() - 10);
        }
        const auto *style = row.widget ? row.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);
        if (removable) {
            const auto action = deleteRect(row.rect);
            const bool hovered = hoveredDelete_ == index;
            if (hovered) {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(QColor(QStringLiteral("#e28088")));
                painter->setBrush(QColor(QStringLiteral("#713941")));
                painter->drawRoundedRect(action.adjusted(0, 0, -1, -1), 4, 4);
                painter->restore();
            }
            deleteIcon_.paint(painter, action.adjusted(5, 5, -5, -5), Qt::AlignCenter,
                              hovered ? QIcon::Active : QIcon::Normal);
        }
    }

private:
    QAbstractItemView *const view_;
    QPersistentModelIndex hoveredDelete_;
    const QIcon deleteIcon_ = uiIcon(UiIcon::Delete);
};

PresetCombo::PresetCombo(QWidget *parent) : QComboBox(parent)
{
    auto *list = new PresetPopupView;
    setView(list);
    delegate_ = new Delegate(list);
    setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    setMaxVisibleItems(9);
    view()->setMouseTracking(true);
    view()->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    view()->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setItemDelegate(delegate_);
}

void PresetCombo::showPopup()
{
    if (count() == 0) return;
    pressedDeleteId_.clear();
    delegate_->setHoveredDelete({});
    auto *list = view();
    auto *popup = list->window();
    popup->setMinimumHeight(0);
    popup->setMaximumHeight(QWIDGETSIZE_MAX);
    QComboBox::showPopup();

    popup->layout()->activate();
    // The popup's native size can leave the final row partly covered by its frame.
    auto *viewport = list->viewport();
    const int visibleRows = qMin(count(), maxVisibleItems());
    int rowsHeight = 0;
    for (int row = 0; row < visibleRows; ++row) {
        rowsHeight += list->sizeHintForRow(row);
    }
    const auto geometry = popup->geometry();
    const auto workArea = popup->screen()->availableGeometry();
    const bool below = geometry.top() >= mapToGlobal(rect().center()).y();
    const int availableHeight = below ? workArea.bottom() - geometry.top() + 1
                                      : geometry.bottom() - workArea.top() + 1;
    const int fullHeight = geometry.height() - viewport->height() + rowsHeight;
    const int height = qMin(fullHeight, availableHeight);
    if (height > geometry.height()) {
        popup->setFixedHeight(height);
        if (!below) popup->move(geometry.left(), geometry.bottom() - height + 1);
    }
    list->scrollToTop();
    // Handle the trailing action before the combo popup can interpret it as a selection.
    viewport->removeEventFilter(this);
    viewport->installEventFilter(this);
}

bool PresetCombo::eventFilter(QObject *watched, QEvent *event)
{
    auto *viewport = view()->viewport();
    if (watched != viewport) return QComboBox::eventFilter(watched, event);
    const auto type = event->type();
    if (type == QEvent::Leave || type == QEvent::Hide) delegate_->setHoveredDelete({});
    if (type != QEvent::MouseMove && type != QEvent::MouseButtonPress &&
        type != QEvent::MouseButtonRelease && type != QEvent::ToolTip) {
        return QComboBox::eventFilter(watched, event);
    }
    const auto point = type == QEvent::ToolTip ? static_cast<QHelpEvent *>(event)->pos()
                                               : static_cast<QMouseEvent *>(event)->position().toPoint();
    const auto index = view()->indexAt(point);
    const auto id = index.data(Qt::UserRole).toString();
    const auto action = deleteRect(view()->visualRect(index));
    const bool onDelete = !id.isEmpty() && action.contains(point);
    if (type == QEvent::MouseMove) {
        delegate_->setHoveredDelete(onDelete ? index : QModelIndex{});
        return QComboBox::eventFilter(watched, event);
    }
    if (type == QEvent::ToolTip) {
        if (!onDelete) return QComboBox::eventFilter(watched, event);
        QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), QStringLiteral("删除配置"), viewport, action);
        return true;
    }
    if (static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton) return QComboBox::eventFilter(watched, event);
    if (type == QEvent::MouseButtonPress) {
        pressedDeleteId_ = onDelete ? id : QString{};
        if (onDelete) return true;
    } else if (!pressedDeleteId_.isEmpty()) {
        const bool confirm = onDelete && id == pressedDeleteId_;
        pressedDeleteId_.clear();
        if (confirm) {
            hidePopup();
            emit deleteRequested(id);
        }
        return true;
    }
    return QComboBox::eventFilter(watched, event);
}

void PresetCombo::paintEvent(QPaintEvent *)
{
    QStyleOptionComboBox option;
    initStyleOption(&option);
    QStylePainter painter(this);
    painter.drawComplexControl(QStyle::CC_ComboBox, option);
    const auto arrow = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
    auto label = option.rect.adjusted(9, 0, -9, 0);
    label.setRight(arrow.left() - 7);
    const auto title = option.fontMetrics.elidedText(option.currentText, Qt::ElideRight, label.width());
    painter.drawItemText(label, Qt::AlignLeft | Qt::AlignVCenter, option.palette,
                         isEnabled(), title, QPalette::ButtonText);
}
