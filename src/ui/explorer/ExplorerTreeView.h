#pragma once

#include "ui/explorer/ExplorerFileSystemModel.h"

#include <QPointer>
#include <QTimer>
#include <QTreeView>

class QLineEdit;
class QMimeData;

namespace litecode::ui {

class ExplorerTreeView final : public QTreeView {
    Q_OBJECT

  public:
    explicit ExplorerTreeView(ExplorerFileSystemModel& model, QWidget* parent = nullptr);

    void beginCreateEditor(const QModelIndex& parent, bool directory);
    void beginRenameEditor(const QModelIndex& index, const QString& initialName);
    void endInlineEditor();
    void setInlineEditorError(const QString& message);
    [[nodiscard]] bool hasInlineEditor() const;
    [[nodiscard]] bool isInlineEditing(const QModelIndex& index) const;
    void setRootDropTarget(QWidget& target);
    void copySelection(bool cut);
    void pasteFiles(const QModelIndex& target);
    [[nodiscard]] bool canPasteFiles() const;
    [[nodiscard]] QStringList selectedPaths() const;
    void clearCutClipboard();

    static constexpr int fileIconWidth = 16;
    static constexpr int fileIconHeight = 22;
    static constexpr int itemTextInset = 4;

  signals:
    void inlineEditAccepted(const QString& name);
    void inlineEditCancelled();
    void entryClicked(const QModelIndex& index);
    void filesDropped(const QStringList& paths, const QString& folder, Qt::DropAction action);
    void filesPasted(const QStringList& paths, const QString& folder, Qt::DropAction action);

  protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void startDrag(Qt::DropActions supportedActions) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void drawBranches(QPainter* painter, const QRect& rect,
                      const QModelIndex& index) const override;
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                 const QModelIndex& index) const override;

  private:
    friend class ExplorerItemDelegate;
    void registerInlineEditor(QLineEdit* editor);
    void acceptInlineEditor();
    void cancelInlineEditor();
    [[nodiscard]] int contentRightEdge() const;
    [[nodiscard]] QModelIndex folderForIndex(const QModelIndex& index) const;
    [[nodiscard]] static QStringList localFilePaths(const QMimeData* data);
    [[nodiscard]] QModelIndex dropFolder(const QPoint& position) const;
    void updateDropTarget(const QModelIndex& folder);
    bool handleDropEvent(QDropEvent& event, const QModelIndex& folder);

    ExplorerFileSystemModel& files_;
    QPersistentModelIndex hoveredIndex_;
    QPersistentModelIndex inlineEditIndex_;
    QPointer<QLineEdit> inlineEditor_;
    QPointer<QWidget> rootDropTarget_;
    QPersistentModelIndex dropFolder_;
    QTimer expandOnDrag_;
    bool selectingWithModifier_{};
    bool inlineEditCancellationSent_{};
};

} // namespace litecode::ui
