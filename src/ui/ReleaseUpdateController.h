#pragma once

#include "core/ReleaseUpdate.h"

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>

#include <memory>

class QAction;
class QMainWindow;

namespace litecode::ui {

class ReleaseUpdateController final : public QObject {
    Q_OBJECT

  public:
    ReleaseUpdateController(QMainWindow& window, QAction& action);
    ~ReleaseUpdateController() override;
    void runAction();
    bool cancelExtractionForClose();

  private:
    void check(bool interactive);
    void download();
    void extract();
    void finishExtraction(int code, QProcess::ExitStatus status);
    bool finishCancellation();
    void fail(const QString& message);

    QMainWindow& window_;
    QAction& action_;
    QNetworkAccessManager network_;
    QFile archive_;
    QCryptographicHash digest_{QCryptographicHash::Sha256};
    std::unique_ptr<QTemporaryDir> staging_;
    std::optional<core::ReleaseAsset> asset_;
    QString readyExecutable_;
    qint64 received_{};
    bool writeFailed_{};
    bool closeAfterExtraction_{};
    QProcess extractor_;
};

} // namespace litecode::ui
