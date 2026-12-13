#include "ui/ExtensionsPanel.h"
#include "extensions/ConfigurationService.h"
#include "extensions/ExtensionManager.h"
#include "extensions/NativeExtensionInstaller.h"
#include "ui/ConfirmationDialog.h"
#include "ui/Theme.h"
#include "ui/ThemedIcon.h"
#include "ui/TransientScrollBars.h"
#include "ui/commands/CommandRegistry.h"
#include "ui/components/ComponentTokens.h"
#include "ui/components/Controls.h"
#include "ui/components/TreeDisclosure.h"
#include "ui/extensions/ExtensionDetailsPage.h"
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>

namespace litecode::ui {
namespace {
enum ExtensionRowRole {
    IdRole = Qt::UserRole,
    EnabledRole,
    StatusRole,
    IconRole,
    SummaryRole,
    PublisherRole
};
constexpr components::ComponentMetrics extensionMetrics;
constexpr int narrowExtensionListWidth = 250;
constexpr int extensionLineHeight = 20;

class ExtensionDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        const int lineCount = 2 + !index.data(PublisherRole).toString().isEmpty() +
                              !index.data(StatusRole).toString().isEmpty();
        return {0, lineCount * extensionLineHeight + 2 * extensionMetrics.horizontalPadding};
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const bool dark = qApp->property("litecodeDarkTheme").toBool();
        const auto theme = Theme::tokens(dark);
        painter->save();
        painter->setClipRect(option.rect);
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        components::paintTreeRowHighlight(*painter, option.rect.adjusted(4, 0, -4, 0),
                                          selected  ? theme.listSelectionBackground
                                          : hovered ? theme.listHoverBackground
                                                    : QColor{});
        auto icon = QIcon(index.data(IconRole).toString());
        if (icon.isNull())
            icon = themedIcon(":/icons/extensions.svg", dark);
        const bool narrow = option.rect.width() <= narrowExtensionListWidth;
        const int iconSize = narrow ? 24 : 36;
        const int iconTextGap =
            narrow ? extensionMetrics.spacingMedium : 2 * extensionMetrics.spacingMedium;
        const int inset = extensionMetrics.horizontalPadding;
        icon.paint(painter, QRect(option.rect.left() + inset,
                                  option.rect.top() + (option.rect.height() - iconSize) / 2,
                                  iconSize, iconSize));
        const int textOffset = inset + iconSize + iconTextGap;
        QRect line(option.rect.left() + textOffset, option.rect.top() + inset,
                   qMax(0, option.rect.width() - textOffset - inset), extensionLineHeight);
        const auto drawLine = [&](const QString& text) {
            painter->drawText(
                line, Qt::AlignVCenter,
                painter->fontMetrics().elidedText(text, Qt::ElideRight, line.width()));
            line.translate(0, extensionLineHeight);
        };
        auto font = option.font;
        font.setPixelSize(extensionMetrics.bodyFontSize);
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        painter->setPen(selected ? theme.listSelectionForeground : theme.foreground);
        drawLine(index.data().toString());
        font.setWeight(QFont::Normal);
        painter->setFont(font);
        painter->setPen(theme.mutedForeground);
        drawLine(index.data(SummaryRole).toString());
        font.setPixelSize(extensionMetrics.labelFontSize);
        painter->setFont(font);
        const auto publisher = index.data(PublisherRole).toString();
        if (!publisher.isEmpty()) {
            painter->setPen(selected ? theme.listSelectionForeground : theme.foreground);
            drawLine(publisher);
        }
        painter->setPen(theme.mutedForeground);
        drawLine(index.data(StatusRole).toString());
        painter->restore();
    }
};
} // namespace
ExtensionsPanel::ExtensionsPanel(CommandRegistry* commands, QWidget* parent) : QWidget(parent) {
    setObjectName("extensionsPanel");
    setAttribute(Qt::WA_StyledBackground, true);
    directory_ = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                     .filePath("extensions");
    manager_ = new extensions::ExtensionManager(directory_, this);
    connect(&manager_->configuration(), &extensions::ConfigurationService::fileUpdated, this,
            &ExtensionsPanel::configurationFileUpdated);
    connect(&manager_->configuration(), &extensions::ConfigurationService::diagnostic, this,
            &ExtensionsPanel::configurationDiagnostic);
    QPointer<CommandRegistry> registry(commands);
    manager_->setWorkbenchCommandSource(
        [registry] {
            QStringList ids;
            if (!registry)
                return ids;
            for (const auto& id : registry->registeredIds())
                if (!id.startsWith("extension:"))
                    ids.append(id);
            return ids;
        },
        [registry](const QString& id) { return registry && registry->invoke(id); });
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* toolbar = new QWidget(this);
    toolbar->setObjectName("extensionsToolbar");
    auto* tools = new QHBoxLayout(toolbar);
    constexpr auto metrics = extensionMetrics;
    tools->setContentsMargins(metrics.horizontalPadding, metrics.spacingSmall,
                              metrics.horizontalPadding, metrics.spacingMedium);
    tools->setSpacing(metrics.spacingSmall);
    filter_ = new components::Input(toolbar);
    filter_->setObjectName("extensionSearch");
    filter_->setPlaceholderText(tr("Search extensions"));
    filter_->setAccessibleName(filter_->placeholderText());
    filter_->setMinimumWidth(0);
    tools->addWidget(filter_, 1);
    auto* more = new components::IconButton(toolbar);
    more->setIconSize({16, 16});
    more->setToolTip(tr("Extension actions"));
    setThemedIcon(more, ":/icons/more.svg");
    tools->addWidget(more);
    layout->addWidget(toolbar);
    importStatus_ = new QLabel(this);
    importStatus_->setTextFormat(Qt::PlainText);
    importStatus_->setWordWrap(true);
    importStatus_->setContentsMargins(12, 4, 12, 4);
    importStatus_->hide();
    layout->addWidget(importStatus_);
    auto* installedHeader = new QWidget(this);
    auto* installedLayout = new QHBoxLayout(installedHeader);
    installedLayout->setContentsMargins(metrics.horizontalPadding, metrics.spacingMedium,
                                        metrics.horizontalPadding, metrics.spacingSmall);
    auto* installedTitle = new QLabel(tr("Installed"), installedHeader);
    installedTitle->setObjectName("extensionsInstalledTitle");
    installedLayout->addWidget(installedTitle, 1);
    installedCount_ = new QLabel(installedHeader);
    installedCount_->setObjectName("extensionsInstalledCount");
    installedCount_->setAlignment(Qt::AlignCenter);
    installedLayout->addWidget(installedCount_);
    layout->addWidget(installedHeader);
    list_ = new components::List(this);
    list_->setObjectName("nativeExtensions");
    list_->setMouseTracking(true);
    list_->setTextElideMode(Qt::ElideRight);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setItemDelegate(new ExtensionDelegate(list_));
    TransientScrollBars::install(list_);
    layout->addWidget(list_, 1);
    empty_ = new QLabel(this);
    empty_->setObjectName("extensionsEmpty");
    empty_->setTextFormat(Qt::PlainText);
    empty_->setWordWrap(true);
    empty_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    empty_->setContentsMargins(12, 8, 12, 12);
    layout->addWidget(empty_);
    empty_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    layout->insertWidget(layout->indexOf(list_), empty_);
    connect(filter_, &QLineEdit::textChanged, this, &ExtensionsPanel::render);
    connect(more, &QToolButton::clicked, this, [this, more] {
        components::Menu menu(this);
        menu.addAction(tr("Install Extension from File…"), this, [this] { chooseImport(false); })
            ->setEnabled(!importing_);
        menu.addAction(tr("Install Extension from Folder…"), this, [this] { chooseImport(true); })
            ->setEnabled(!importing_);
        menu.exec(more->mapToGlobal(QPoint(0, more->height())));
    });
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        auto* item = list_->itemAt(point);
        if (!item)
            return;
        list_->setCurrentItem(item);
        const auto id = item->data(Qt::UserRole).toString();
        const bool enabled = item->data(Qt::UserRole + 1).toBool();
        components::Menu menu(this);
        if (enabled) {
            for (const auto& view : manager_->nativeViews().contributions()) {
                if (view.owner != id)
                    continue;
                menu.addAction(tr("Open %1").arg(view.title), this,
                               [this, viewId = view.id] { emit nativeViewOpenRequested(viewId); });
            }
        }
        menu.addAction(enabled ? tr("Disable") : tr("Enable"), this,
                       [this, id, enabled] { changeEnabled(id, !enabled); })
            ->setEnabled(!importing_);
        menu.addAction(tr("Uninstall"), this, [this, id] { uninstallExtension(id); })
            ->setEnabled(!importing_);
        menu.addSeparator();
        menu.addAction(tr("Show Details"), this, [this, id] { emit detailsRequested(id); });
        menu.exec(list_->viewport()->mapToGlobal(point));
    });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        emit detailsRequested(item->data(Qt::UserRole).toString());
    });
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        emit detailsRequested(item->data(Qt::UserRole).toString());
    });
    connect(manager_, &extensions::ExtensionManager::changed, this, &ExtensionsPanel::render);
    connect(manager_, &extensions::ExtensionManager::uninstallFinished, this,
            [this](const QString& id, bool removed, const QString& error) {
                importing_ = false;
                importStatus_->setText(error.isEmpty()
                                           ? (removed ? tr("Uninstalled %1.").arg(id)
                                                      : tr("Could not uninstall %1.").arg(id))
                                           : error);
                importStatus_->show();
                emit enabledStateChanged();
            });
    connect(manager_, &extensions::ExtensionManager::openFileRequested, this,
            &ExtensionsPanel::openFileRequested);
    connect(manager_, &extensions::ExtensionManager::informationMessage, this,
            [this](const QString& message) {
                ConfirmationDialog::showMessage(this, tr("Extension"), message);
            });
    connect(manager_, &extensions::ExtensionManager::documentFormatResult, this,
            &ExtensionsPanel::documentFormatResult);
    connect(manager_, &extensions::ExtensionManager::debugAdapterResult, this,
            &ExtensionsPanel::debugAdapterResult);
    render();
}
void ExtensionsPanel::chooseImport(bool folder) {
    if (importing_)
        return;
    auto* picker = new QFileDialog(this, folder ? tr("Install Native Extension from Folder")
                                                : tr("Install Native Extension from File"));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(folder ? QFileDialog::Directory : QFileDialog::ExistingFile);
    if (folder) {
        picker->setOption(QFileDialog::ShowDirsOnly);
        const QDir executableDirectory(QCoreApplication::applicationDirPath());
        for (const auto& path :
             {extensions::bundledExtensionDirectory(executableDirectory.absolutePath()),
              executableDirectory.filePath("../../extension-packages")}) {
            if (path.isEmpty())
                continue;
            const QDir packages(path);
            if (packages.exists()) {
                picker->setDirectory(packages.absolutePath());
                break;
            }
        }
    } else {
        picker->setNameFilter(tr("Native extensions (*.dll *.so *.dylib);;All files (*)"));
    }
    connect(picker, &QFileDialog::fileSelected, this, &ExtensionsPanel::importExtension);
    picker->open();
}
void ExtensionsPanel::importExtension(const QString& source) {
    if (importing_ || source.isEmpty())
        return;
    importing_ = true;
    importStatus_->setText(tr("Installing native extension…"));
    importStatus_->show();
    const auto mode = QFileInfo(source).isDir() ? extensions::ExtensionInstallMode::Enabled
                                                : extensions::ExtensionInstallMode::Disabled;
    auto* watcher = new QFutureWatcher<extensions::NativeExtensionInstallResult>(this);
    connect(
        watcher, &QFutureWatcher<extensions::NativeExtensionInstallResult>::finished, this,
        [this, watcher, mode] {
            const auto result = watcher->result();
            watcher->deleteLater();
            importing_ = false;
            if (!result.error.isEmpty()) {
                importStatus_->setText(result.error);
                return;
            }
            manager_->discover();
            revealExtension(result.id);
            const auto installed = manager_->extensions();
            const auto extension =
                std::find_if(installed.cbegin(), installed.cend(),
                             [&result](const auto& entry) { return entry.id == result.id; });
            const bool enabled = extension != installed.cend() && extension->enabled;
            if (enabled) {
                emit enabledStateChanged();
                importStatus_->setText(tr("Installed and enabled %1.").arg(result.id));
            } else if (mode == extensions::ExtensionInstallMode::Disabled) {
                importStatus_->setText(tr("Installed %1. Choose Enable to use it.").arg(result.id));
            } else if (extension != installed.cend() && !extension->error.isEmpty()) {
                importStatus_->setText(extension->error);
            } else {
                importStatus_->setText(tr("Installed %1, but could not enable it.").arg(result.id));
            }
        });
    const auto directory = directory_;
    watcher->setFuture(QtConcurrent::run([source, directory, mode] {
        return extensions::installNativeExtension(source, directory, mode);
    }));
}
void ExtensionsPanel::discover() {
    const auto packages =
        extensions::bundledExtensionDirectory(QCoreApplication::applicationDirPath());
    if (packages.isEmpty()) {
        manager_->discover();
        return;
    }
    auto* watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
        const auto errors = watcher->result();
        watcher->deleteLater();
        manager_->discover();
        emit enabledStateChanged();
        if (!errors.isEmpty()) {
            importStatus_->setText(errors.join('\n'));
            importStatus_->show();
        }
    });
    const auto directory = directory_;
    watcher->setFuture(QtConcurrent::run([packages, directory] {
        return extensions::installBundledExtensions(packages, directory);
    }));
}
void ExtensionsPanel::revealExtension(const QString& id) {
    filter_->clear();
    for (int row = 0; row < list_->count(); ++row) {
        auto* item = list_->item(row);
        if (item->data(Qt::UserRole).toString() != id)
            continue;
        list_->setCurrentItem(item);
        list_->scrollToItem(item);
        list_->setFocus(Qt::OtherFocusReason);
        break;
    }
}
ExtensionDetailsPage* ExtensionsPanel::createDetailsPage(const QString& id) {
    auto* page = new ExtensionDetailsPage(*manager_, id);
    connect(page, &ExtensionDetailsPage::enableRequested, this,
            [this, id](bool enabled) { changeEnabled(id, enabled); });
    connect(page, &ExtensionDetailsPage::uninstallRequested, this,
            [this, id] { uninstallExtension(id); });
    return page;
}
void ExtensionsPanel::changeEnabled(const QString& id, bool enabled) {
    if (importing_)
        return;
    if (!manager_->setEnabled(id, enabled))
        ConfirmationDialog::showMessage(
            this, tr("Extensions"), tr("Could not change extension state. Check its diagnostic."));
    else
        emit enabledStateChanged();
}
void ExtensionsPanel::uninstallExtension(const QString& id) {
    if (importing_)
        return;
    if (ConfirmationDialog::ask(
            this, tr("Uninstall Extension"),
            tr("Uninstall %1? Its host will stop and its installed package will be removed. "
               "Settings and saved chat history will be kept.")
                .arg(id),
            tr("Uninstall"), {}, tr("Cancel")) != ConfirmationChoice::Primary)
        return;
    importing_ = true;
    importStatus_->setText(tr("Uninstalling %1?").arg(id));
    importStatus_->show();
    if (!manager_->uninstall(id)) {
        importing_ = false;
        importStatus_->setText(
            tr("Could not start uninstall. Another operation may be in progress."));
    }
}
void ExtensionsPanel::setWorkspace(const QString& path) { manager_->setWorkspace(path); }
void ExtensionsPanel::activateForLanguage(const QString& languageId) {
    manager_->activateForLanguage(languageId);
}
void ExtensionsPanel::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshThemedIcons(this, qApp->property("litecodeDarkTheme").toBool());
}
QStringList ExtensionsPanel::commandIds() const {
    QStringList ids;
    for (const auto& contribution : manager_->commandContributions())
        ids.append(contribution.id);
    return ids;
}
QVector<extensions::DebuggerContribution> ExtensionsPanel::debuggerContributions() const {
    return manager_->debuggerContributions();
}
quint64 ExtensionsPanel::requestDebugAdapter(const QString& type, const QJsonObject& configuration,
                                             const QString& sessionId,
                                             const QJsonValue& folderOverride) {
    return manager_->requestDebugAdapter(type, configuration, sessionId, folderOverride);
}
QString ExtensionsPanel::commandTitle(const QString& id) const {
    for (const auto& command : manager_->commandContributions())
        if (command.id == id)
            return command.category.isEmpty() ? command.title
                                              : command.category + ": " + command.title;
    return id;
}
void ExtensionsPanel::executeCommand(const QString& id) {
    if (!manager_->executeCommand(id))
        ConfirmationDialog::showMessage(this, tr("Extensions"), tr("Extension command failed."));
}
QVector<extensions::FormatterContribution>
ExtensionsPanel::formatterContributions(const QString& languageId) const {
    return manager_->formatterContributions(languageId);
}
quint64 ExtensionsPanel::requestDocumentFormat(const QString& languageId, const QString& text,
                                               const QString& extensionId) {
    return manager_->requestDocumentFormat(languageId, text, extensionId);
}
void ExtensionsPanel::setConfigurationWriteGuard(std::function<QString(const QString&)> guard) {
    manager_->configuration().setWriteGuard(std::move(guard));
}
void ExtensionsPanel::render() {
    const QString selected =
        list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toString() : QString();
    list_->clear();
    const auto extensions = manager_->extensions();
    const auto query = filter_->text().trimmed();
    for (const auto& extension : extensions) {
        if (!query.isEmpty() && !(extension.name + ' ' + extension.id + ' ' + extension.publisher)
                                     .contains(query, Qt::CaseInsensitive))
            continue;
        auto* item = new QListWidgetItem(extension.name, list_);
        const auto summary = extension.description.isEmpty() ? extension.id : extension.description;
        const auto status = extension.uninstalling       ? tr("Uninstalling…")
                            : !extension.error.isEmpty() ? extension.error
                            : extension.enabled          ? QString{}
                                                         : tr("Disabled");
        item->setData(IdRole, extension.id);
        item->setData(EnabledRole, extension.enabled);
        item->setData(IconRole, extension.iconPath);
        item->setData(SummaryRole, summary);
        item->setData(PublisherRole, extension.publisher);
        item->setData(StatusRole, status);
        QStringList accessibleDescription{summary};
        if (!extension.publisher.isEmpty())
            accessibleDescription.append(tr("Publisher: %1").arg(extension.publisher));
        if (!status.isEmpty())
            accessibleDescription.append(status);
        item->setData(Qt::AccessibleDescriptionRole, accessibleDescription.join('\n'));
        if (!extension.error.isEmpty())
            item->setToolTip(extension.error);
        if (extension.id == selected)
            list_->setCurrentItem(item);
    }
    empty_->setText(extensions.isEmpty()
                        ? tr("No extensions installed. Use the actions menu to install a native "
                             "extension from a folder or library file.")
                        : tr("No matching extensions."));
    empty_->setVisible(list_->count() == 0);
    installedCount_->setText(locale().toString(list_->count()));
    installedCount_->setAccessibleName(
        tr("%n installed extension(s) shown", nullptr, list_->count()));
    list_->setVisible(true);
    emit commandsChanged(commandIds());
    emit debuggersChanged();
}
} // namespace litecode::ui
