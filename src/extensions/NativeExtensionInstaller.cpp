#include "extensions/NativeExtensionInstaller.h"
#include "extensions/ExtensionManager.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QLibrary>
#include <QLockFile>
#include <QPluginLoader>
#include <QSettings>
#include <QTemporaryDir>

namespace litecode::extensions {
namespace {
constexpr auto defaultHashFile = ".enabled-by-default";
constexpr auto bundledMarker = "bundled-extensions.marker";

NativeExtensionInstallResult installPackage(const QString& source, const QDir& root,
                                            ExtensionInstallMode mode, const QString& expectedId,
                                            bool* alreadyInstalled = nullptr) {
    NativeExtensionInstallResult result;
    const auto fail = [&result](const QString& error) {
        result.error = error;
        return result;
    };
    const QFileInfo selected(source);
    if (!selected.exists() || selected.isSymLink())
        return fail("Select a native extension library or package folder, not a link.");
    const auto files =
        selected.isDir()
            ? QDir(selected.absoluteFilePath()).entryInfoList(QDir::Files | QDir::NoSymLinks)
            : QFileInfoList{selected};
    QFileInfo plugin;
    QJsonObject manifest;
    for (const auto& file : files) {
        if (!QLibrary::isLibrary(file.fileName()))
            continue;
        const auto metadata = QPluginLoader(file.absoluteFilePath()).metaData();
        if (!metadata.value("IID").toString().startsWith("org.litecode.Extension/"))
            continue;
        if (!plugin.filePath().isEmpty())
            return fail(
                "A package must contain exactly one LiteCode extension library at its root.");
        plugin = file;
        manifest = metadata.value("MetaData").toObject();
    }
    if (plugin.filePath().isEmpty()) {
        if (selected.isDir())
            return fail("No LiteCode extension library in this folder. Select the built package "
                        "folder containing the library and its bundled files.");
        if (selected.suffix().compare("vsix", Qt::CaseInsensitive) == 0)
            return fail("Select a native LiteCode package folder. VS Code .vsix packages are not "
                        "supported.");
        return fail("The selected file is not a native LiteCode extension library.");
    }
    const auto validation = ExtensionManager::validateManifest(manifest);
    if (!validation.isEmpty())
        return fail(validation);
    result.id = manifest.value("id").toString();
    if (!expectedId.isEmpty() && result.id != expectedId)
        return fail("The bundled extension does not match its package identity.");
    // An existing version may still be loaded by a host. Never overwrite it or
    // silently install a duplicate identity; explicit update management is separate.
    QDirIterator installed(root.absolutePath(), QDir::Files | QDir::NoSymLinks,
                           QDirIterator::Subdirectories);
    while (installed.hasNext()) {
        const auto path = installed.next();
        if (QLibrary::isLibrary(path) &&
            QPluginLoader(path).metaData().value("MetaData").toObject().value("id").toString() ==
                result.id) {
            if (alreadyInstalled)
                *alreadyInstalled = true;
            return fail(
                "This extension is already installed. Existing libraries were not changed.");
        }
    }
    QTemporaryDir stage(root.filePath(".install-XXXXXX"));
    if (!stage.isValid())
        return fail("Cannot stage the extension package.");
    const QDir staged(stage.path());
    if (selected.isDir()) {
        const QDir from(selected.absoluteFilePath());
        const auto relativeRoot = from.relativeFilePath(root.absolutePath());
        if (relativeRoot == "." ||
            (!relativeRoot.startsWith("../") && !QDir::isAbsolutePath(relativeRoot)))
            return fail("The source package must not contain the installed extensions folder.");
        QDirIterator contents(from.absolutePath(),
                              QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                              QDirIterator::Subdirectories);
        qint64 total = 0;
        int count = 0;
        while (contents.hasNext()) {
            contents.next();
            const auto file = contents.fileInfo();
            if (file.isSymLink() || (!file.isDir() && !file.isFile()))
                return fail("Extension packages cannot contain links or special files.");
            if (++count > 20000 ||
                (total += file.isFile() ? file.size() : 0) > qint64(2) * 1024 * 1024 * 1024)
                return fail("Extension package exceeds the installation size limit.");
            const auto relative = from.relativeFilePath(file.absoluteFilePath());
            if (relative == defaultHashFile && file.isFile())
                continue;
            const auto target = staged.filePath(relative);
            if (file.isDir() ? !QDir().mkpath(target)
                             : (!QDir().mkpath(QFileInfo(target).absolutePath()) ||
                                !QFile::copy(file.absoluteFilePath(), target)))
                return fail("Cannot copy extension package: " + relative);
        }
    } else if (!QFile::copy(plugin.absoluteFilePath(), staged.filePath(plugin.fileName()))) {
        return fail("Cannot copy extension library.");
    }
    const auto stagedLibrary = staged.filePath(plugin.fileName());
    const auto stagedMetadata = QPluginLoader(stagedLibrary).metaData();
    if (stagedMetadata.value("MetaData").toObject() != manifest ||
        !stagedMetadata.value("IID").toString().startsWith("org.litecode.Extension/"))
        return fail("The extension changed while being copied. Installation was not committed.");
    if (mode == ExtensionInstallMode::Enabled) {
        const auto hash = extensionLibraryHash(stagedLibrary);
        QFile receipt(staged.filePath(defaultHashFile));
        if (hash.isEmpty() || !receipt.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            receipt.write(hash) != hash.size() || !receipt.flush())
            return fail("Cannot record default extension enablement.");
    }
    const auto destination = root.filePath(result.id + '-' + manifest.value("version").toString());
    if (QFileInfo::exists(destination) || !QDir().rename(stage.path(), destination))
        return fail("Cannot commit extension installation. No installed library was replaced.");
    stage.setAutoRemove(false);
    result.path = QDir(destination).filePath(plugin.fileName());
    return result;
}
} // namespace

QByteArray extensionLibraryHash(const QString& path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) ? hash.result().toHex()
                                                                 : QByteArray{};
}

QByteArray defaultEnabledExtensionHash(const QString& path) {
    QFile receipt(QFileInfo(path).dir().filePath(defaultHashFile));
    return receipt.size() == 64 && receipt.open(QIODevice::ReadOnly) ? receipt.read(64)
                                                                     : QByteArray{};
}

NativeExtensionInstallResult installNativeExtension(const QString& source,
                                                    const QString& extensionsDirectory,
                                                    ExtensionInstallMode mode) {
    const QDir root(QFileInfo(extensionsDirectory).absoluteFilePath());
    if (!QDir().mkpath(root.absolutePath()))
        return {{}, {}, "Cannot create the extensions folder."};
    QLockFile lock(root.filePath(".install.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(15000))
        return {{}, {}, "Another extension installation is in progress."};
    return installPackage(source, root, mode, {});
}

QString bundledExtensionDirectory(const QString& executableDirectory) {
    const QDir executable(executableDirectory);
#ifdef Q_OS_MACOS
    const auto path = executable.absoluteFilePath("../Resources/extensions");
#else
    const auto path = executable.absoluteFilePath("../extensions");
#endif
    return QFileInfo(QDir(path).filePath(bundledMarker)).isFile() ? QDir::cleanPath(path)
                                                                  : QString{};
}

QStringList installBundledExtensions(const QString& packagesDirectory,
                                     const QString& extensionsDirectory) {
    const QDir packages(packagesDirectory);
    if (packagesDirectory.isEmpty() || !QFileInfo(packages.filePath(bundledMarker)).isFile())
        return {};
    const QDir root(QFileInfo(extensionsDirectory).absoluteFilePath());
    if (!QDir().mkpath(root.absolutePath()))
        return {"Cannot create the extensions folder."};
    QStringList errors;
    for (const auto* name : {"codex", "python-debugger", "javascript-debugger", "java-debugger",
                             "cpp-debugger", "markdown"}) {
        const auto source = packages.filePath(QString::fromLatin1(name));
        if (!QFileInfo(source).isDir())
            continue;
        QLockFile lock(root.filePath(".install.lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(15000)) {
            errors.append("Another extension package operation is in progress.");
            break;
        }
        const auto id = QStringLiteral("litecode.") + QString::fromLatin1(name);
        QSettings bundled(root.filePath("bundled.ini"), QSettings::IniFormat);
        if (bundled.value(id).toBool())
            continue;
        bool alreadyInstalled = false;
        const auto result =
            installPackage(source, root, ExtensionInstallMode::Enabled, id, &alreadyInstalled);
        if (!result.error.isEmpty() && !alreadyInstalled) {
            errors.append(id + ": " + result.error);
            continue;
        }
        bundled.setValue(id, true);
        bundled.sync();
        if (bundled.status() != QSettings::NoError)
            errors.append(id + ": Cannot record bundled extension installation.");
    }
    return errors;
}
} // namespace litecode::extensions
