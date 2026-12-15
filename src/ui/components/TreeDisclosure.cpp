#include "ui/components/TreeDisclosure.h"
#include "ui/Theme.h"
#include "ui/ThemedIcon.h"
#include "ui/components/ComponentTokens.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QTimer>
#include <QTreeView>
#include <utility>

namespace litecode::ui::components {
namespace {
class TreeDisclosure final : public QObject {
  public:
    TreeDisclosure(QTreeView& tree, std::function<bool(const QModelIndex&)> expandable,
                   bool preserveSelection)
        : QObject(&tree), tree_(tree), expandable_(std::move(expandable)),
          preserveSelection_(preserveSelection) {
        tree_.setExpandsOnDoubleClick(false);
        tree_.viewport()->installEventFilter(this);
        toggleTimer_.setSingleShot(true);
        connect(&toggleTimer_, &QTimer::timeout, this, &TreeDisclosure::applyPendingToggle);
    }

  protected:
    bool eventFilter(QObject*, QEvent* event) override {
        // Qt sends the second press of a fast pair as MouseButtonDblClick.
        // Row disclosure still toggles once per click.
        const bool press = event->type() == QEvent::MouseButtonPress ||
                           event->type() == QEvent::MouseButtonDblClick;
        if (!press && event->type() != QEvent::MouseButtonRelease)
            return false;
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton)
            return false;
        // A new press can arrive before the previous release's timer.
        if (press && toggleTimer_.isActive()) {
            toggleTimer_.stop();
            applyPendingToggle();
        }
        const auto row = tree_.indexAt(mouse->position().toPoint()).siblingAtColumn(0);
        if (press) {
            if (preserveSelection_ &&
                mouse->modifiers().testAnyFlags(Qt::ControlModifier | Qt::ShiftModifier)) {
                pressed_ = QPersistentModelIndex{};
                return false;
            }
            pressed_ = QPersistentModelIndex(row);
            expandedAtPress_ = row.isValid() && tree_.isExpanded(row);
        } else {
            const auto pressed = std::exchange(pressed_, {});
            if (pressed.isValid() && row == pressed && expandable_(row)) {
                // Qt handles its native chevron first. Apply the row action
                // only when that click did not already change the branch.
                pending_ = pressed;
                pendingExpanded_ = expandedAtPress_;
                toggleTimer_.start(0);
            }
        }
        return false;
    }

  private:
    void applyPendingToggle() {
        const auto index = std::exchange(pending_, {});
        if (index.isValid() && tree_.isExpanded(index) == pendingExpanded_)
            tree_.setExpanded(index, !pendingExpanded_);
    }

    QTreeView& tree_;
    std::function<bool(const QModelIndex&)> expandable_;
    QPersistentModelIndex pressed_;
    QPersistentModelIndex pending_;
    QTimer toggleTimer_;
    bool expandedAtPress_{};
    bool pendingExpanded_{};
    bool preserveSelection_{};
};
} // namespace

void enableTreeRowDisclosure(QTreeView& tree, std::function<bool(const QModelIndex&)> expandable,
                             bool preserveSelection) {
    new TreeDisclosure(tree, std::move(expandable), preserveSelection);
}

void paintTreeRowHighlight(QPainter& painter, const QRect& row, const QColor& color) {
    if (!color.isValid() || row.isEmpty())
        return;
    constexpr int radius = ComponentMetrics{}.radiusSmall;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(row), radius, radius);
    painter.restore();
}

void paintTreeRowState(QPainter& painter, const QRect& row, const ThemeTokens& theme, bool selected,
                       bool hovered) {
    if (selected || hovered)
        paintTreeRowHighlight(painter, row,
                              selected ? theme.listSelectionBackground : theme.listHoverBackground);
}

void paintTreeDisclosure(QPainter& painter, const QRect& branch, bool expanded, bool dark) {
    static const QIcon lightCollapsed = themedIcon(":/icons/chevron-right.svg", false);
    static const QIcon lightExpanded = themedIcon(":/icons/chevron-down.svg", false);
    static const QIcon darkCollapsed = themedIcon(":/icons/chevron-right.svg", true);
    static const QIcon darkExpanded = themedIcon(":/icons/chevron-down.svg", true);
    constexpr int extent = ComponentMetrics{}.treeDisclosureSize;
    const QRect iconRect(branch.right() - extent, branch.center().y() - extent / 2, extent, extent);
    const QIcon& collapsedIcon = dark ? darkCollapsed : lightCollapsed;
    const QIcon& expandedIcon = dark ? darkExpanded : lightExpanded;
    (expanded ? expandedIcon : collapsedIcon).paint(&painter, iconRect, Qt::AlignCenter);
}
} // namespace litecode::ui::components
