#include "core/ReleaseUpdate.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVersionNumber>

namespace litecode::core {
namespace {
#ifdef Q_OS_MACOS
constexpr auto markerName = "LiteCode.app/Contents/Resources/litecode-release-version";
#else
constexpr auto markerName = "litecode-release-version";
#endif
constexpr auto receiptName = "active-release";
constexpr auto releaseDownloadBase = "https://github.com/krai1101/litecode/releases/download/";

bool validVersion(const QString& version) {
    static const QRegularExpression pattern(
        R"(\A(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\z)");
    return pattern.match(version).hasMatch();
}

QString readVersion(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64)
        return {};
    const auto version = QString::fromLatin1(file.readAll()).trimmed();
    return validVersion(version) ? version : QString{};
}

bool newer(const QString& next, const QString& current) {
    return validVersion(next) && validVersion(current) &&
           QVersionNumber::fromString(next) > QVersionNumber::fromString(current);
}
} // namespace

QString releasePlatform() {
#if defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
    return QStringLiteral("win64");
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
    return QStringLiteral("Darwin");
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return QStringLiteral("Linux");
#else
    return {};
#endif
}

ReleaseCheck checkReleaseMetadata(const QByteArray& json, const QString& currentVersion,
                                  const QString& platform) {
    const auto release = QJsonDocument::fromJson(json).object();
    const auto tag = release.value("tag_name").toString();
    const auto version = tag.mid(1);
    if (!tag.startsWith('v') || !validVersion(version) || !validVersion(currentVersion) ||
        release.value("draft").toBool() || release.value("prerelease").toBool())
        return {{}, QCoreApplication::translate("ReleaseUpdate", "Invalid release metadata.")};
    if (!newer(version, currentVersion))
        return {};

    const auto name = QStringLiteral("LiteCode-%1-%2.zip").arg(version, platform);
    const auto expectedUrl = QString::fromLatin1(releaseDownloadBase) + tag + '/' + name;
    static const QRegularExpression digestPattern(R"(\Asha256:([a-fA-F0-9]{64})\z)");
    for (const auto& value : release.value("assets").toArray()) {
        const auto asset = value.toObject();
        if (asset.value("name").toString() != name ||
            asset.value("browser_download_url").toString() != expectedUrl)
            continue;
        const auto digest = digestPattern.match(asset.value("digest").toString());
        const auto size = asset.value("size").toInteger();
        if (digest.hasMatch() && size > 0 && size <= 2LL * 1024 * 1024 * 1024)
            return {ReleaseAsset{version, QUrl(expectedUrl),
                                 digest.captured(1).toLatin1().toLower(), size},
                    {}};
    }
    return {{},
            QCoreApplication::translate("ReleaseUpdate",
                                        "No verified update package for this platform.")};
}

QString updateStorePath() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath(QStringLiteral("updates"));
}

QString releaseExecutable(const QString& packageRoot, const QString& version) {
    const QDir package(packageRoot);
    if (!validVersion(version) || readVersion(package.filePath(markerName)) != version)
        return {};
#ifdef Q_OS_WIN
    const QFileInfo executable(package.filePath("bin/LiteCode.exe"));
#elif defined(Q_OS_MACOS)
    const QFileInfo executable(package.filePath("LiteCode.app/Contents/MacOS/LiteCode"));
#else
    const QFileInfo executable(package.filePath("bin/LiteCode"));
#endif
    return executable.isFile() && executable.isExecutable() && !executable.isSymLink()
               ? executable.canonicalFilePath()
               : QString{};
}

QString runningReleaseRoot() {
    const QDir executableDir(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    const auto root = QDir::cleanPath(executableDir.absoluteFilePath("../../.."));
#else
    const auto root = QDir::cleanPath(executableDir.absoluteFilePath(".."));
#endif
    const auto path = releaseExecutable(root, QCoreApplication::applicationVersion());
    return !path.isEmpty() &&
                   path == QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath()
               ? root
               : QString{};
}

QString activatedUpdate() {
    if (runningReleaseRoot().isEmpty())
        return {};
    const QDir store(updateStorePath());
    const auto version = readVersion(store.filePath(receiptName));
    return newer(version, QCoreApplication::applicationVersion())
               ? releaseExecutable(store.filePath(version), version)
               : QString{};
}

bool activateRunningUpdate() {
    const auto version = QCoreApplication::applicationVersion();
    if (!validVersion(version))
        return false;
    const QDir store(updateStorePath());
    const auto package = QFileInfo(store.filePath(version)).canonicalFilePath();
    const auto running = runningReleaseRoot();
    if (package.isEmpty() || running.isEmpty() || package != QFileInfo(running).canonicalFilePath())
        return false;
    QLockFile lock(store.filePath(".activation.lock"));
    if (!lock.tryLock())
        return false;
    const auto receipt = store.filePath(receiptName);
    if (newer(readVersion(receipt), version))
        return false;
    QSaveFile file(receipt);
    const auto contents = version.toLatin1() + '\n';
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() &&
           file.commit();
}

} // namespace litecode::core
