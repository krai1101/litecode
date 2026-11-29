#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/TreeDisclosure.h"
#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QtMath>

namespace litecode::ui::components {
void Menu::paintEvent(QPaintEvent* event) {
    if (property("uiMenuStyle") != "popover") {
        QMenu::paintEvent(event);
        return;
    }
    const auto theme = Theme::tokens(qApp->property("litecodeDarkTheme").toBool());
    const auto ratio = devicePixelRatioF();
    const qreal pixel = 1.0 / ratio;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath surface;
    surface.addRoundedRect(QRectF(rect()).adjusted(pixel / 2, pixel / 2, -pixel / 2, -pixel / 2),
                           14, 14);
    auto border = theme.foreground;
    border.setAlpha(30);
    painter.setPen(QPen(border, pixel));
    painter.setBrush(theme.menuSurface);
    painter.drawPath(surface);
    painter.setClipPath(surface);
    auto body = font();
    body.setWeight(QFont::Normal);
    painter.setFont(body);
    for (auto* action : actions()) {
        if (!action->isVisible())
            continue;
        const auto row = actionGeometry(action);
        if (row.isEmpty())
            continue;
        if (action->isSeparator()) {
            auto color = theme.foreground;
            color.setAlpha(20);
            const qreal y = (qFloor(row.center().y() * ratio) + 0.5) / ratio;
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setPen(QPen(color, pixel));
            painter.drawLine(QPointF(row.left(), y), QPointF(row.right(), y));
            painter.setRenderHint(QPainter::Antialiasing);
            continue;
        }
        if (action == activeAction() && action->isEnabled()) {
            paintTreeRowHighlight(painter, row, theme.menuSelectionBackground);
        }
        const auto detail = action->property("uiMenuDetail").toString();
        const auto color = action->isEnabled() || !detail.isEmpty() ? theme.foreground
                                                                    : theme.disabledForeground;
        const auto visual = [&](const QRect& logical) {
            return QStyle::visualRect(layoutDirection(), row, logical);
        };
        constexpr int iconExtent = 14;
        const QRect leadingIcon(row.left(), row.center().y() - iconExtent / 2,
                                iconExtent, iconExtent);
        const QRect trailingIcon(row.right() - iconExtent + 1, leadingIcon.top(),
                                 iconExtent, iconExtent);
        const auto trailingCenter = QRectF(visual(trailingIcon)).center();
        const auto source = action->property("uiIconSource").toString();
        if (!source.isEmpty() || !action->icon().isNull()) {
            const QIcon icon = source.isEmpty() ? action->icon() : QIcon(source);
            auto pixmap = icon.pixmap(leadingIcon.size(), ratio);
            QPainter tint(&pixmap);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(pixmap.rect(), color);
            tint.end();
            painter.drawPixmap(
                visual(action->property("uiTrailingIcon").toBool() ? trailingIcon : leadingIcon),
                pixmap);
        }
        painter.setPen(color);
        const auto text = action->text().section('\t', 0, 0);
        auto labelArea = row.adjusted(22, 0, -18, 0);
        if (!detail.isEmpty()) {
            const QFontMetrics metrics(body);
            const int labelWidth = qMin(metrics.horizontalAdvance(text), labelArea.width() / 2);
            QRect detailArea = labelArea.adjusted(labelWidth + 8, 0, 0, 0);
            detailArea.setRight(trailingIcon.right());
            painter.setPen(theme.mutedForeground);
            painter.drawText(visual(detailArea), Qt::AlignVCenter | Qt::AlignTrailing,
                             metrics.elidedText(detail, Qt::ElideRight, detailArea.width()));
            painter.setPen(color);
            labelArea.setRight(detailArea.left() - 8);
        }
        const auto textRect = visual(labelArea);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeading,
                         QFontMetrics(body).elidedText(text, Qt::ElideRight, textRect.width()));
        if (action->menu() || action->property("uiMenuDisclosure").toBool()) {
            const qreal direction = layoutDirection() == Qt::RightToLeft ? -1 : 1;
            QPainterPath chevron;
            if (action->property("uiMenuDisclosureOpen").toBool()) {
                chevron.moveTo(trailingCenter + QPointF(-4, -2));
                chevron.lineTo(trailingCenter + QPointF(0, 2));
                chevron.lineTo(trailingCenter + QPointF(4, -2));
            } else {
                chevron.moveTo(trailingCenter + QPointF(-2 * direction, -4));
                chevron.lineTo(trailingCenter + QPointF(2 * direction, 0));
                chevron.lineTo(trailingCenter + QPointF(-2 * direction, 4));
            }
            painter.setPen(QPen(color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(chevron);
        } else if (action->isChecked()) {
            QPainterPath check;
            check.moveTo(trailingCenter + QPointF(-5, 0));
            check.lineTo(trailingCenter + QPointF(-2, 3));
            check.lineTo(trailingCenter + QPointF(5, -4));
            painter.setPen(QPen(color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(check);
        }
    }
}
} // namespace litecode::ui::components
