#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <optional>

namespace litecode::core {

struct ReleaseAsset {
    QString version;
    QUrl downloadUrl;
    QByteArray sha256;
    qint64 size{};
};

struct ReleaseCheck {
    std::optional<ReleaseAsset> update;
    QString error;
};

QString releasePlatform();
ReleaseCheck checkReleaseMetadata(const QByteArray& json, const QString& currentVersion,
                                  const QString& platform);
QString updateStorePath();
QString releaseExecutable(const QString& packageRoot, const QString& version);
QString runningReleaseRoot();
QString activatedUpdate();
bool activateRunningUpdate();
inline constexpr auto activateUpdateArgument = "--litecode-activate-update";
inline constexpr auto restartExecutableProperty = "litecodeUpdateRestartExecutable";

} // namespace litecode::core
