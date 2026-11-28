#include "ui/explorer/ExplorerTreeView.h"

#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QUrl>

#include <algorithm>

namespace litecode::ui {
QStringList ExplorerTreeView::localFilePaths(const QMimeData* data) {
    QStringList paths;
    if (!data)
        return paths;
    for (const auto& url : data->urls()) {
        const auto path = url.toLocalFile();
        if (url.isLocalFile() && QDir::isAbsolutePath(path))
            paths.append(QDir::cleanPath(path));
    }
    return paths;
}

namespace {
Qt::DropAction fileAction(const QDropEvent& event, const ExplorerTreeView& tree) {
#ifdef Q_OS_MACOS
    constexpr auto copyModifier = Qt::AltModifier;
#else
    constexpr auto copyModifier = Qt::ControlModifier;
#endif
    const auto action = event.source() != &tree || event.modifiers().testFlag(copyModifier)
                            ? Qt::CopyAction
                            : Qt::MoveAction;
    return event.possibleActions().testFlag(action) ? action : Qt::IgnoreAction;
}

bool containsDrop(const QString& source, const QString& folder) {
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    return folder.compare(source, sensitivity) == 0 ||
           folder.startsWith(source + QLatin1Char('/'), sensitivity);
}
} // namespace

void ExplorerTreeView::setRootDropTarget(QWidget& target) {
    if (rootDropTarget_)
        rootDropTarget_->removeEventFilter(this);
    rootDropTarget_ = &target;
    target.setAcceptDrops(true);
    target.installEventFilter(this);
}

bool ExplorerTreeView::eventFilter(QObject* watched, QEvent* event) {
    if (watched == rootDropTarget_) {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove ||
            event->type() == QEvent::Drop) {
            auto* drop = static_cast<QDropEvent*>(event);
            return handleDropEvent(*drop, rootIndex());
        }
    }
    return QTreeView::eventFilter(watched, event);
}

void ExplorerTreeView::startDrag(Qt::DropActions) {
    if (hasInlineEditor())
        return;
    QList<QUrl> urls;
    for (const auto& path : selectedPaths())
        urls.append(QUrl::fromLocalFile(path));
    if (urls.isEmpty())
        return;
    auto* drag = new QDrag(this);
    auto* mime = new QMimeData;
    mime->setUrls(urls);
    drag->setMimeData(mime);
    // All filesystem operations are owned by the drop handler. Qt's default
    // model drag would also remove source rows after a successful move.
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
}

QModelIndex ExplorerTreeView::dropFolder(const QPoint& position) const {
    return folderForIndex(indexAt(position));
}

QModelIndex ExplorerTreeView::folderForIndex(const QModelIndex& row) const {
    if (files_.isTemporaryEntry(row))
        return {};
    if (!row.isValid())
        return rootIndex();
    return files_.isDir(row) ? row : row.parent();
}

void ExplorerTreeView::updateDropTarget(const QModelIndex& folder) {
    if (dropFolder_ == folder)
        return;
    dropFolder_ = QPersistentModelIndex(folder);
    expandOnDrag_.stop();
    if (folder.isValid() && folder != rootIndex() && !isExpanded(folder))
        expandOnDrag_.start();
    viewport()->update();
}

bool ExplorerTreeView::handleDropEvent(QDropEvent& event, const QModelIndex& folder) {
    const auto action = fileAction(event, *this);
    if (!folder.isValid() || action == Qt::IgnoreAction || !event.mimeData()->hasUrls() ||
        hasInlineEditor()) {
        event.ignore();
        return false;
    }
    const auto paths = localFilePaths(event.mimeData());
    const auto target = QDir::cleanPath(files_.filePath(folder));
    if (paths.isEmpty() ||
        std::any_of(paths.cbegin(), paths.cend(),
                    [&](const QString& path) { return containsDrop(path, target); }) ||
        (action == Qt::MoveAction &&
         std::all_of(paths.cbegin(), paths.cend(), [&](const QString& path) {
             return QFileInfo(path).absolutePath() == target;
         }))) {
        event.ignore();
        return false;
    }
    event.setDropAction(action);
    event.accept();
    if (event.type() == QEvent::Drop)
        emit filesDropped(paths, target, action);
    return true;
}

void ExplorerTreeView::dragEnterEvent(QDragEnterEvent* event) {
    if (rootIndex().isValid() && !hasInlineEditor() &&
        !localFilePaths(event->mimeData()).isEmpty() &&
        fileAction(*event, *this) != Qt::IgnoreAction) {
        setState(DraggingState);
        event->accept();
    } else {
        event->ignore();
    }
}

void ExplorerTreeView::dragMoveEvent(QDragMoveEvent* event) {
    const auto folder = dropFolder(event->position().toPoint());
    QTreeView::dragMoveEvent(event);
    const bool accepted = handleDropEvent(*event, folder);
    updateDropTarget(accepted ? folder : QModelIndex{});
    if (!accepted)
        stopAutoScroll();
}

void ExplorerTreeView::dragLeaveEvent(QDragLeaveEvent* event) {
    updateDropTarget({});
    QTreeView::dragLeaveEvent(event);
}

void ExplorerTreeView::dropEvent(QDropEvent* event) {
    updateDropTarget({});
    stopAutoScroll();
    setState(NoState);
    handleDropEvent(*event, dropFolder(event->position().toPoint()));
}
} // namespace litecode::ui
