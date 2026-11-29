#include "ui/extensions/NativeMenu.h"
#include "ui/ThemedIcon.h"
#include "ui/components/Controls.h"
#include "ui/components/PopupSurface.h"
#include <QAction>
#include <QHash>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPalette>
#include <QPointer>
#include <QStyle>
namespace litecode::ui {
namespace {
QRect positionMenu(QMenu& menu, QWidget& anchor, Qt::Alignment alignment) {
    bool preferAbove = false;
    for (auto* parent = anchor.parentWidget(); parent; parent = parent->parentWidget())
        if (parent->property("nativeAppearance") == "composer") {
            preferAbove = true;
            break;
        }
    menu.setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    menu.ensurePolished();
    const auto bounds =
        PopupSurface::anchoredGeometry(anchor, menu.sizeHint().expandedTo(menu.minimumSize()), true,
                                       preferAbove, alignment);
    if (bounds.isValid()) {
        menu.setMinimumSize(menu.minimumSize().boundedTo(bounds.size()));
        menu.setMaximumSize(bounds.size());
    }
    return bounds;
}
class NativeActionMenu final : public components::Menu {
  public:
    using components::Menu::Menu;

    void setAnchor(QWidget& anchor, Qt::Alignment alignment) {
        anchor_ = &anchor;
        alignment_ = alignment;
    }
    void addDisclosure(QAction& action, const QList<QAction*>& details) {
        disclosures_.insert(&action, details);
        action.setProperty("uiMenuDisclosure", true);
        for (auto* detail : details)
            detail->setVisible(false);
    }

  protected:
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && toggle(actionAt(event->pos()))) {
            event->accept();
            return;
        }
        components::Menu::mouseReleaseEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter ||
             event->key() == Qt::Key_Space) &&
            toggle(activeAction())) {
            event->accept();
            return;
        }
        components::Menu::keyPressEvent(event);
    }

  private:
    bool toggle(QAction* action) {
        const auto group = disclosures_.constFind(action);
        if (group == disclosures_.cend() || !action->isEnabled())
            return false;
        const bool expanded = !action->property("uiMenuDisclosureOpen").toBool();
        action->setProperty("uiMenuDisclosureOpen", expanded);
        for (auto* detail : *group)
            detail->setVisible(expanded);
        if (anchor_) {
            const auto bounds = positionMenu(*this, *anchor_, alignment_);
            if (bounds.isValid())
                setGeometry(bounds);
        } else {
            adjustSize();
        }
        update();
        return true;
    }
    QHash<QAction*, QList<QAction*>> disclosures_;
    QPointer<QWidget> anchor_;
    Qt::Alignment alignment_{Qt::AlignLeft};
};

void stylePopover(components::Menu& menu) {
    menu.setProperty("uiMenuStyle", "popover");
    // Windows requires a frameless window for per-pixel transparency. Without
    // it, the unpainted area outside rounded corners becomes opaque black.
    menu.setWindowFlag(Qt::FramelessWindowHint);
    menu.setAttribute(Qt::WA_TranslucentBackground);
    menu.style()->unpolish(&menu);
    menu.style()->polish(&menu);
    menu.setMinimumWidth(220);
}
void populate(NativeActionMenu& menu, const QVector<extensions::NativeControl>& items,
              const std::function<void(const QString&)>& activated) {
    using extensions::NativeControlAppearance;
    using extensions::NativeControlKind;
    for (const auto& item : items) {
        if (!item.visible)
            continue;
        if (item.kind == NativeControlKind::Separator) {
            menu.addSeparator();
            continue;
        }
        QAction* action;
        if (item.kind == NativeControlKind::Column) {
            action = menu.addAction(item.text);
            const auto first = menu.actions().size();
            populate(menu, item.children, activated);
            menu.addDisclosure(*action, menu.actions().mid(first));
        } else if (!item.children.isEmpty()) {
            auto* child = new NativeActionMenu(item.text, &menu);
            stylePopover(*child);
            populate(*child, item.children, activated);
            action = menu.addMenu(child);
        } else {
            action = menu.addAction(item.text);
            if (item.kind == NativeControlKind::Button)
                QObject::connect(action, &QAction::triggered, &menu,
                                 [activated, id = item.id] { activated(id); });
        }
        action->setObjectName(item.id);
        action->setEnabled(item.enabled && (item.kind == NativeControlKind::Button ||
                                             item.kind == NativeControlKind::Column));
        action->setCheckable(item.checked);
        action->setChecked(item.checked);
        if (item.kind == NativeControlKind::Label && item.text.contains('\t'))
            action->setProperty("uiMenuDetail", item.text.section('\t', 1));
        if (!item.iconPath.isEmpty()) {
            action->setProperty("uiIconSource", item.iconPath);
            action->setProperty("uiTrailingIcon",
                                item.kind == NativeControlKind::Button && item.children.isEmpty() &&
                                    item.appearance == NativeControlAppearance::Plain);
            const auto color = menu.palette().color(QPalette::Text);
            action->setIcon(tintedIcon(item.iconPath, color, color));
        }
    }
}
} // namespace
void showNativeMenu(QMenu& menu, QWidget& anchor, Qt::Alignment alignment) {
    if (auto* native = dynamic_cast<NativeActionMenu*>(&menu))
        native->setAnchor(anchor, alignment);
    const auto bounds = positionMenu(menu, anchor, alignment);
    if (!bounds.isValid()) {
        menu.deleteLater();
        return;
    }
    menu.popup(bounds.topLeft());
}
QMenu* createNativeMenu(const extensions::NativeControl& control, QWidget* parent,
                        std::function<void(const QString&)> activated) {
    auto* menu = new NativeActionMenu(parent);
    menu->setObjectName(control.id + ".menu");
    stylePopover(*menu);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    populate(*menu, control.children, activated);
    return menu;
}
} // namespace litecode::ui
