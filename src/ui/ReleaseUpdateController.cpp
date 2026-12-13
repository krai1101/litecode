#include "ui/ReleaseUpdateController.h"

#include "ui/ConfirmationDialog.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMainWindow>
#include <QNetworkReply>
#include <QStatusBar>
#include <QStorageInfo>
#include <QTimer>

namespace litecode::ui {
namespace {
constexpr qint64 metadataLimit = 1024 * 1024;

QNetworkRequest updateRequest(const QUrl& url) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(30'000);
    request.setRawHeader("User-Agent",
                         "LiteCode/" + QCoreApplication::applicationVersion().toUtf8());
    return request;
}

QString extractionProgram() {
#ifdef Q_OS_WIN
    return QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/tar.exe");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("/usr/bin/tar");
#else
    return QFileInfo("/usr/bin/unzip").isExecutable() ? QStringLiteral("/usr/bin/unzip")
                                                      : QStringLiteral("/usr/bin/bsdtar");
#endif
}
} // namespace

ReleaseUpdateController::ReleaseUpdateController(QMainWindow& window, QAction& action)
    : QObject(&window), window_(window), action_(action) {
    connect(&extractor_, &QProcess::finished, this, &ReleaseUpdateController::finishExtraction);
    connect(&extractor_, &QProcess::started, this, [this] {
        if (closeAfterExtraction_)
            extractor_.kill();
    });
    connect(&extractor_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !finishCancellation())
            fail(tr("Could not start the ZIP extractor."));
    });
    if (!core::runningReleaseRoot().isEmpty() && !core::releasePlatform().isEmpty()) {
        const auto checkInBackground = [this] {
            if (action_.isEnabled() && !asset_)
                check(false);
        };
        QTimer::singleShot(5000, this, checkInBackground);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, checkInBackground);
        timer->start(std::chrono::hours(4));
    }
}

ReleaseUpdateController::~ReleaseUpdateController() {
    extractor_.disconnect(this);
    if (extractor_.state() != QProcess::NotRunning)
        extractor_.kill();
    archive_.close();
}

bool ReleaseUpdateController::cancelExtractionForClose() {
    const auto state = extractor_.state();
    if (state == QProcess::NotRunning)
        return false;
    closeAfterExtraction_ = true;
    if (state == QProcess::Running)
        extractor_.kill();
    return true;
}

bool ReleaseUpdateController::finishCancellation() {
    if (!closeAfterExtraction_)
        return false;
    closeAfterExtraction_ = false;
    fail(tr("Update preparation canceled."));
    QTimer::singleShot(0, this, [this] { window_.close(); });
    return true;
}

void ReleaseUpdateController::runAction() {
    if (!action_.isEnabled())
        return;
    if (!readyExecutable_.isEmpty()) {
        if (window_.close())
            qApp->setProperty(core::restartExecutableProperty, readyExecutable_);
    } else if (asset_) {
        download();
    } else {
        check(true);
    }
}

void ReleaseUpdateController::check(bool interactive) {
    if (core::runningReleaseRoot().isEmpty() || core::releasePlatform().isEmpty()) {
        if (interactive)
            window_.statusBar()->showMessage(
                tr("Updates are available for official release packages."), 6000);
        return;
    }
    action_.setEnabled(false);
    action_.setText(tr("Checking for Updates…"));
    auto request =
        updateRequest(QUrl("https://api.github.com/repos/krai1101/litecode/releases/latest"));
    request.setRawHeader("Accept", "application/vnd.github+json");
    auto* reply = network_.get(request);
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > metadataLimit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, interactive] {
        reply->deleteLater();
        action_.setEnabled(true);
        action_.setText(tr("Check for Updates…"));
        if (reply->error() != QNetworkReply::NoError) {
            if (interactive)
                window_.statusBar()->showMessage(tr("Could not check for updates. Try again."),
                                                 6000);
            return;
        }
        auto result = core::checkReleaseMetadata(reply->readAll(), qApp->applicationVersion(),
                                                 core::releasePlatform());
        if (!result.update) {
            if (interactive)
                window_.statusBar()->showMessage(
                    result.error.isEmpty() ? tr("LiteCode is up to date.") : result.error, 6000);
            return;
        }
        asset_ = std::move(result.update);
        action_.setText(tr("Update to %1").arg(asset_->version));
        window_.statusBar()->showMessage(
            tr("LiteCode %1 is available in the Help menu.").arg(asset_->version), 10000);
        if (interactive &&
            ConfirmationDialog::ask(
                &window_, tr("LiteCode Update"),
                tr("LiteCode %1 is available. Download it now?").arg(asset_->version), tr("Update"),
                {}, tr("Cancel")) == ConfirmationChoice::Primary)
            download();
    });
}

void ReleaseUpdateController::download() {
    if (!QFileInfo(extractionProgram()).isExecutable()) {
        fail(tr("The system ZIP extractor is unavailable."));
        return;
    }
    const QDir store(core::updateStorePath());
    if (!QDir().mkpath(store.path())) {
        fail(tr("Could not create the update folder."));
        return;
    }
    const auto available = QStorageInfo(store.path()).bytesAvailable();
    if (available >= 0 && available < asset_->size * 4) {
        fail(tr("There is not enough free disk space to stage the update."));
        return;
    }
    staging_ = std::make_unique<QTemporaryDir>(store.filePath(".download-XXXXXX"));
    if (!staging_->isValid()) {
        fail(tr("Could not stage the update."));
        return;
    }
    archive_.setFileName(QDir(staging_->path()).filePath("update.zip"));
    if (!archive_.open(QIODevice::WriteOnly)) {
        fail(tr("Could not open the update download file."));
        return;
    }
    action_.setEnabled(false);
    action_.setText(tr("Downloading Update…"));
    digest_.reset();
    received_ = 0;
    writeFailed_ = false;
    auto* reply = network_.get(updateRequest(asset_->downloadUrl));
    const auto receive = [this, reply] {
        while (reply->bytesAvailable() && !writeFailed_) {
            const auto chunk = reply->read(128 * 1024);
            if (chunk.isEmpty())
                break;
            received_ += chunk.size();
            if (received_ > asset_->size || archive_.write(chunk) != chunk.size()) {
                writeFailed_ = true;
                reply->abort();
                break;
            }
            digest_.addData(chunk);
        }
    };
    connect(reply, &QNetworkReply::readyRead, this, receive);
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        const auto percent = qBound(qint64(0), received * 100 / asset_->size, qint64(100));
        window_.statusBar()->showMessage(
            tr("Downloading LiteCode %1 · %2%").arg(asset_->version).arg(percent));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, receive] {
        reply->deleteLater();
        receive();
        const bool flushed = archive_.flush();
        archive_.close();
        if (reply->error() != QNetworkReply::NoError || writeFailed_ || !flushed ||
            received_ != asset_->size || digest_.result().toHex() != asset_->sha256) {
            fail(tr("The download could not be verified. Try updating again."));
            return;
        }
        extract();
    });
}

void ReleaseUpdateController::extract() {
    const QDir staging(staging_->path());
    if (!staging.mkdir("package")) {
        fail(tr("Could not prepare the extracted package."));
        return;
    }
    const auto target = staging.filePath("package");
    const auto program = extractionProgram();
    const auto args = program.endsWith("/unzip")
                          ? QStringList{"-q", archive_.fileName(), "-d", target}
                          : QStringList{"-xf", archive_.fileName(), "-C", target};
    action_.setText(tr("Preparing Update…"));
    window_.statusBar()->showMessage(tr("Preparing LiteCode %1…").arg(asset_->version));
    extractor_.setStandardOutputFile(QProcess::nullDevice());
    extractor_.setStandardErrorFile(QProcess::nullDevice());
    extractor_.start(program, args);
}

void ReleaseUpdateController::finishExtraction(int code, QProcess::ExitStatus status) {
    if (finishCancellation())
        return;
    if (status != QProcess::NormalExit || code != 0) {
        fail(tr("Could not extract the LiteCode update."));
        return;
    }
    const QDir extracted(QDir(staging_->path()).filePath("package"));
    auto source = extracted.path();
    if (core::releaseExecutable(source, asset_->version).isEmpty()) {
        const auto children = extracted.entryList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                  QDir::Hidden | QDir::System);
        if (children.size() == 1)
            source = extracted.filePath(children.first());
    }
    if (QFileInfo(source).isSymLink() ||
        core::releaseExecutable(source, asset_->version).isEmpty()) {
        fail(tr("The update archive does not contain the expected LiteCode package."));
        return;
    }
    const QDir store(core::updateStorePath());
    QLockFile lock(store.filePath(".stage.lock"));
    const auto target = store.filePath(asset_->version);
    if (!lock.tryLock() || (!QFileInfo::exists(target) && !QDir().rename(source, target))) {
        fail(tr("Could not stage the update. Close any other LiteCode windows and try again."));
        return;
    }
    readyExecutable_ = core::releaseExecutable(target, asset_->version);
    if (readyExecutable_.isEmpty()) {
        fail(tr("The staged update package is invalid."));
        return;
    }
    staging_.reset();
    action_.setEnabled(true);
    action_.setText(tr("Restart to Update"));
    window_.statusBar()->showMessage(
        tr("LiteCode %1 is ready. Choose Restart to Update in the Help menu.")
            .arg(asset_->version));
}

void ReleaseUpdateController::fail(const QString& message) {
    archive_.close();
    staging_.reset();
    action_.setEnabled(true);
    action_.setText(tr("Update to %1").arg(asset_->version));
    window_.statusBar()->showMessage(message, 10000);
}

} // namespace litecode::ui
