#include "ui/controllers/ExplorerController.h"
#include "core/FileSystemPath.h"

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QScopedValueRollback>
#include <QSet>
#include <QtConcurrent>
#include <algorithm>
#include <utility>

namespace litecode::ui {

ExplorerController::ExplorerController(workspace::WorkspaceService& workspace, QObject* parent)
    : QObject(parent), workspace_(workspace) {
    connect(&workspace_, &workspace::WorkspaceService::workspaceChanged, this,
            [this](const QString& rootPath) {
                selectedPath_.clear();
                pendingDeletePath_.clear();
                pendingDeleteIdentity_.clear();
                activeEdit_.reset();
                emit workspaceRootChanged(rootPath);
            });
}

ExplorerController::~ExplorerController() = default;

QString ExplorerController::workspaceRoot() const { return workspace_.rootPath(); }

bool ExplorerController::hasWorkspace() const { return workspace_.hasWorkspace(); }

QString ExplorerController::selectedPath() const { return selectedPath_; }

const ExplorerEditRequest* ExplorerController::activeEdit() const { return activeEdit_.get(); }

bool ExplorerController::openWorkspace(const QString& folderPath, QString* errorMessage) {
    return workspace_.openFolder(folderPath, errorMessage);
}

void ExplorerController::setSelectedPath(const QString& path) {
    selectedPath_ = resolvedSelection(path);
}

void ExplorerController::requestRefresh() {
    if (workspace_.hasWorkspace())
        emit refreshRequested(workspace_.rootPath());
}

bool ExplorerController::transferEntries(const QStringList& paths, const QString& destination,
                                         Qt::DropAction action) {
    if (action == Qt::MoveAction) {
        QVector<workspace::WorkspacePathMove> moves;
        QString error;
        const bool succeeded = workspace_.transferPaths(paths, destination, false, &moves, &error);
        for (const auto& move : moves)
            emit entryMoved(move.previousPath, move.path);
        if (!succeeded)
            emit operationFailed(error);
        return succeeded;
    }
    if (action != Qt::CopyAction)
        return false;
    if (copying_) {
        emit operationFailed(tr("An Explorer copy is already in progress."));
        return false;
    }
    const auto root = workspace_.rootPath();
    copying_ = true;
    auto* copy = new QFutureWatcher<QString>(this);
    connect(copy, &QFutureWatcher<QString>::finished, this, [this, copy] {
        const auto error = copy->result();
        copy->deleteLater();
        copying_ = false;
        if (!error.isEmpty())
            emit operationFailed(error);
    });
    copy->setFuture(QtConcurrent::run([paths, destination, root] {
        workspace::WorkspaceService workspace;
        QString error;
        if (workspace.openFolder(root, &error))
            workspace.transferPaths(paths, destination, true, nullptr, &error);
        return error;
    }));
    return true;
}

void ExplorerController::beginCreate(bool directory, const QString& parentDirectory) {
    if (!workspace_.hasWorkspace()) {
        emit operationFailed(tr("Open a workspace folder before creating an item."));
        return;
    }
    QString requestedParent = parentDirectory;
    if (requestedParent.isEmpty() && activeEdit_ &&
        (activeEdit_->kind == ExplorerEditKind::NewFile ||
         activeEdit_->kind == ExplorerEditKind::NewDirectory)) {
        requestedParent = activeEdit_->parentDirectory;
    }
    const QString parent = resolvedCreationParent(requestedParent);
    if (parent.isEmpty()) {
        emit operationFailed(tr("Choose a folder inside the workspace."));
        return;
    }
    // An inline editor may lose focus only after the toolbar/context-menu action has
    // started. End the old edit before publishing the next request so that stale
    // focus events cannot cancel the new operation.
    if (activeEdit_) {
        activeEdit_.reset();
        emit editCancelled();
    }
    activeEdit_ = std::make_unique<ExplorerEditRequest>(ExplorerEditRequest{
        directory ? ExplorerEditKind::NewDirectory : ExplorerEditKind::NewFile, parent, {}, {}});
    emit editRequested(*activeEdit_);
}

void ExplorerController::beginRename(const QString& path) {
    const QString source = resolvedSelection(path.isEmpty() ? selectedPath_ : path);
    if (source.isEmpty() || source == workspace_.rootPath()) {
        emit operationFailed(tr("Choose an item inside the workspace to rename."));
        return;
    }
    if (activeEdit_) {
        activeEdit_.reset();
        emit editCancelled();
    }
    const QFileInfo info(source);
    activeEdit_ = std::make_unique<ExplorerEditRequest>(ExplorerEditRequest{
        ExplorerEditKind::Rename, info.dir().absolutePath(), source, info.fileName()});
    emit editRequested(*activeEdit_);
}

bool ExplorerController::commitEdit(const QString& name) {
    if (!activeEdit_)
        return false;

    const ExplorerEditRequest request = *activeEdit_;
    QString path;
    QString error;
    bool succeeded = false;
    switch (request.kind) {
    case ExplorerEditKind::NewFile:
        succeeded = workspace_.createFile(request.parentDirectory, name, &path, &error);
        break;
    case ExplorerEditKind::NewDirectory:
        succeeded = workspace_.createDirectory(request.parentDirectory, name, &path, &error);
        break;
    case ExplorerEditKind::Rename:
        succeeded = workspace_.renamePath(request.sourcePath, name, &path, &error);
        break;
    }
    if (!succeeded) {
        emit operationFailed(error);
        return false;
    }

    activeEdit_.reset();
    selectedPath_ = path;
    if (request.kind == ExplorerEditKind::Rename)
        emit entryRenamed(request.sourcePath, path);
    else
        emit entryCreated(path, request.kind == ExplorerEditKind::NewDirectory);
    return true;
}

void ExplorerController::cancelEdit() {
    if (!activeEdit_)
        return;
    activeEdit_.reset();
    emit editCancelled();
}

void ExplorerController::requestDelete() { deleteEntries(prepareDeletion({selectedPath_})); }

ExplorerDeletion ExplorerController::prepareDeletion(const QStringList& paths) {
    ExplorerDeletion deletion{workspace_.rootPath(), {}};
    const auto sensitivity = core::fileSystemCaseSensitivity(deletion.workspaceRoot);
    const auto key = [sensitivity](const QString& path) {
        const auto clean = QDir::fromNativeSeparators(path);
        return sensitivity == Qt::CaseSensitive ? clean : clean.toCaseFolded();
    };
    QSet<QString> seen, selectedDirectories;
    QStringList selection;
    for (const auto& requested : paths) {
        const auto path = resolvedSelection(requested);
        if (path.isEmpty() || key(path) == key(deletion.workspaceRoot)) {
            emit operationFailed(tr("Choose items inside the workspace to delete."));
            return {};
        }
        const auto normalized = key(path);
        if (seen.contains(normalized))
            continue;
        seen.insert(normalized);
        selection.append(path);
        const QFileInfo entry(path);
        if (entry.isDir() && !entry.isSymLink() && !entry.isJunction())
            selectedDirectories.insert(normalized);
    }
    for (const auto& path : selection) {
        // A selected directory already includes its visible selected children.
        bool covered = false;
        auto parent = QFileInfo(path).absolutePath();
        while (key(parent) != key(deletion.workspaceRoot)) {
            if (selectedDirectories.contains(key(parent))) {
                covered = true;
                break;
            }
            const auto next = QFileInfo(parent).absolutePath();
            if (next == parent)
                break;
            parent = next;
        }
        if (covered)
            continue;
        auto identity = workspace::WorkspaceService::entryIdentity(path);
        if (identity.isEmpty()) {
            emit operationFailed(tr("A selected item could not be identified safely."));
            return {};
        }
        deletion.entries.append({path, std::move(identity)});
    }
    return deletion;
}

void ExplorerController::deleteEntries(const ExplorerDeletion& deletion) {
    if (deleting_ || deletion.entries.isEmpty())
        return;
    const QScopedValueRollback guard(deleting_, true);
    const auto changed = [&](const ExplorerDeletion::Entry& entry) {
        return workspace_.rootPath() != deletion.workspaceRoot ||
               workspace::WorkspaceService::entryIdentity(entry.path) != entry.identity;
    };
    if (std::any_of(deletion.entries.cbegin(), deletion.entries.cend(), changed)) {
        emit operationFailed(tr("An item selected for deletion has changed."));
        return;
    }
    for (const auto& entry : deletion.entries) {
        if (changed(entry)) {
            emit operationFailed(tr("An item selected for deletion has changed."));
            break;
        }
        pendingDeletePath_ = entry.path;
        pendingDeleteIdentity_ = entry.identity;
        (void)confirmDelete(entry.path);
        if (!pendingDeletePath_.isEmpty())
            break;
    }
}

bool ExplorerController::confirmDelete(const QString& path) {
    const QString candidate = resolvedSelection(path);
    if (candidate.isEmpty() || candidate != pendingDeletePath_) {
        emit operationFailed(tr("The item selected for deletion has changed."));
        return false;
    }

    QString error;
    if (!workspace_.movePathToTrash(candidate, pendingDeleteIdentity_, &error)) {
        const QFileInfo info(candidate);
        emit permanentDeleteConfirmationRequested({candidate, info.fileName(), info.isDir()},
                                                  error);
        return false;
    }

    pendingDeletePath_.clear();
    pendingDeleteIdentity_.clear();
    selectedPath_.clear();
    emit entryDeleted(candidate, false);
    return true;
}

bool ExplorerController::confirmPermanentDelete(const QString& path) {
    const QString candidate = resolvedSelection(path);
    if (candidate.isEmpty() || candidate != pendingDeletePath_) {
        emit operationFailed(tr("The item selected for deletion has changed."));
        return false;
    }

    QString error;
    if (!workspace_.removePath(candidate, pendingDeleteIdentity_, &error)) {
        pendingDeletePath_.clear();
        pendingDeleteIdentity_.clear();
        emit operationFailed(error);
        return false;
    }

    pendingDeletePath_.clear();
    pendingDeleteIdentity_.clear();
    selectedPath_.clear();
    emit entryDeleted(candidate, true);
    return true;
}

void ExplorerController::cancelDelete(const QString& path) {
    if (path == pendingDeletePath_) {
        pendingDeletePath_.clear();
        pendingDeleteIdentity_.clear();
    }
}

QString ExplorerController::resolvedCreationParent(const QString& requestedParent) const {
    QString parent = requestedParent;
    if (parent.isEmpty() && !selectedPath_.isEmpty()) {
        const QFileInfo selection(selectedPath_);
        parent = selection.isDir() ? selection.absoluteFilePath() : selection.dir().absolutePath();
    }
    if (parent.isEmpty())
        parent = workspace_.rootPath();
    if (!workspace_.containsPath(parent) || !QFileInfo(parent).isDir())
        return {};
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(parent).absoluteFilePath()));
}

QString ExplorerController::resolvedSelection(const QString& requestedPath) const {
    if (requestedPath.isEmpty() || !workspace_.containsEntryPath(requestedPath) ||
        !workspace::WorkspaceService::entryExists(requestedPath)) {
        return {};
    }
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(requestedPath).absoluteFilePath()));
}

} // namespace litecode::ui
