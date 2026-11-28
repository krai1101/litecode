#include "ui/explorer/ExplorerTreeView.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMimeData>
#include <QUrl>
#include <QUuid>

namespace litecode::ui {
namespace {
// Clipboard backends can recreate the MIME object when it is read back.
// Match the current cut token so ordinary file URLs are pasted as copies.
const auto cutFormat = QStringLiteral("application/x-litecode-explorer-cut");
QByteArray cutToken;

bool isCut(const QMimeData* mime) {
    return mime && !cutToken.isEmpty() && mime->data(cutFormat) == cutToken;
}

QKeySequence::StandardKey clipboardCommand(const QKeyEvent& event) {
    for (const auto command : {QKeySequence::Cut, QKeySequence::Copy, QKeySequence::Paste})
        if (event.matches(command))
            return command;
    return QKeySequence::UnknownKey;
}
} // namespace

void ExplorerTreeView::copySelection(bool cut) {
    QList<QUrl> urls;
    for (const auto& path : selectedPaths())
        urls.append(QUrl::fromLocalFile(path));
    if (urls.isEmpty())
        return;
    auto* mime = new QMimeData;
    mime->setUrls(urls);
    cutToken = cut ? QUuid::createUuid().toRfc4122() : QByteArray{};
    if (cut)
        mime->setData(cutFormat, cutToken);
    QApplication::clipboard()->setMimeData(mime);
}

bool ExplorerTreeView::canPasteFiles() const {
    return rootIndex().isValid() &&
           !localFilePaths(QApplication::clipboard()->mimeData()).isEmpty();
}

void ExplorerTreeView::pasteFiles(const QModelIndex& target) {
    const auto* mime = QApplication::clipboard()->mimeData();
    const auto paths = localFilePaths(mime);
    if (paths.isEmpty())
        return;
    auto folder = folderForIndex(target);
    if (folder == target && target.isValid() &&
        paths.contains(QDir::cleanPath(files_.filePath(target))))
        folder = target.parent();
    if (folder.isValid())
        emit filesPasted(paths, files_.filePath(folder),
                         isCut(mime) ? Qt::MoveAction : Qt::CopyAction);
}

void ExplorerTreeView::clearCutClipboard() {
    auto* clipboard = QApplication::clipboard();
    if (isCut(clipboard->mimeData())) {
        cutToken.clear();
        clipboard->clear();
    }
}

bool ExplorerTreeView::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride && !hasInlineEditor() &&
        clipboardCommand(*static_cast<QKeyEvent*>(event)) != QKeySequence::UnknownKey) {
        event->accept();
        return true;
    }
    return QTreeView::event(event);
}

void ExplorerTreeView::keyPressEvent(QKeyEvent* event) {
    if (!hasInlineEditor()) {
        const auto command = clipboardCommand(*event);
        if (command != QKeySequence::UnknownKey) {
            if (command == QKeySequence::Paste)
                pasteFiles(currentIndex());
            else
                copySelection(command == QKeySequence::Cut);
            event->accept();
            return;
        }
    }
    QTreeView::keyPressEvent(event);
}
} // namespace litecode::ui
