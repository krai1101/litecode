#pragma once
#include <functional>

class QColor;
class QModelIndex;
class QPainter;
class QRect;
class QTreeView;

namespace litecode::ui {
struct ThemeTokens;
}

namespace litecode::ui::components {
void enableTreeRowDisclosure(QTreeView& tree, std::function<bool(const QModelIndex&)> expandable,
                             bool preserveSelection = false);
void paintTreeRowHighlight(QPainter& painter, const QRect& row, const QColor& color);
void paintTreeRowState(QPainter& painter, const QRect& row, const ThemeTokens& theme, bool selected,
                       bool hovered);
void paintTreeDisclosure(QPainter& painter, const QRect& branch, bool expanded, bool dark);
} // namespace litecode::ui::components
