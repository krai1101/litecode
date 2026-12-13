#include "core/ReleaseUpdate.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace litecode::core;

class ReleaseUpdateTest final : public QObject {
    Q_OBJECT
  private slots:
    void onlyOffersNewerVerifiedPlatformAsset() {
        const QString name = "LiteCode-0.2.10-win64.zip";
        QJsonObject asset{
            {"name", name},
            {"browser_download_url",
             "https://github.com/krai1101/litecode/releases/download/v0.2.10/" + name},
            {"digest", "sha256:" + QString(64, 'a')},
            {"size", 1234},
        };
        QJsonObject release{{"tag_name", "v0.2.10"}, {"assets", QJsonArray{asset}}};
        const auto check = [&release](const QString& installed, const QString& platform) {
            return checkReleaseMetadata(QJsonDocument(release).toJson(), installed, platform);
        };
        const auto offer = check("0.2.9", "win64");
        QVERIFY(offer.update);
        QCOMPARE(offer.update->version, QString("0.2.10"));
        QCOMPARE(offer.update->size, 1234);
        QCOMPARE(offer.update->sha256, QByteArray(64, 'a'));
        QVERIFY(!check("0.2.10", "win64").update);
        QVERIFY(!check("0.3.0", "win64").update);
        QVERIFY(!check("0.2.9", "Linux").error.isEmpty());

        release["prerelease"] = true;
        QVERIFY(!check("0.2.9", "win64").update);
        release["prerelease"] = false;
        asset["browser_download_url"] = "https://example.test/" + name;
        release["assets"] = QJsonArray{asset};
        QVERIFY(!check("0.2.9", "win64").update);
        asset["browser_download_url"] =
            "https://github.com/krai1101/litecode/releases/download/v0.2.10/" + name;
        asset.remove("digest");
        release["assets"] = QJsonArray{asset};
        QVERIFY(!check("0.2.9", "win64").update);
    }

    void requiresExecutableAndMatchingPackageVersion() {
        QTemporaryDir package;
        QVERIFY(package.isValid());
        QVERIFY(releaseExecutable(package.path(), "0.2.10").isEmpty());
#ifdef Q_OS_MACOS
        QVERIFY(QDir().mkpath(package.filePath("LiteCode.app/Contents/Resources")));
        QFile marker(package.filePath("LiteCode.app/Contents/Resources/litecode-release-version"));
#else
        QFile marker(package.filePath("litecode-release-version"));
#endif
        QVERIFY(marker.open(QIODevice::WriteOnly));
        QCOMPARE(marker.write("0.2.10\n"), 7);
        marker.close();
        QVERIFY(releaseExecutable(package.path(), "0.2.10").isEmpty());
#ifdef Q_OS_WIN
        const QString executable = "bin/LiteCode.exe";
#elif defined(Q_OS_MACOS)
        const QString executable = "LiteCode.app/Contents/MacOS/LiteCode";
#else
        const QString executable = "bin/LiteCode";
#endif
        const auto path = package.filePath(executable);
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile binary(path);
        QVERIFY(binary.open(QIODevice::WriteOnly));
        binary.close();
#ifndef Q_OS_WIN
        QVERIFY(binary.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner));
#endif
        QCOMPARE(releaseExecutable(package.path(), "0.2.10"), QFileInfo(path).canonicalFilePath());
        QVERIFY(releaseExecutable(package.path(), "0.2.11").isEmpty());
    }
};

QTEST_GUILESS_MAIN(ReleaseUpdateTest)
#include "tst_release_update.moc"
