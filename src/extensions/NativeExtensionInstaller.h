#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace litecode::extensions {
struct NativeExtensionInstallResult {
    QString id, path, error;
};
// Private package management. Explicit folder imports and bundled packages
// opt into default enablement for the exact library copied into the store.
enum class ExtensionInstallMode { Disabled, Enabled };
NativeExtensionInstallResult
installNativeExtension(const QString& source, const QString& extensionsDirectory,
                       ExtensionInstallMode mode = ExtensionInstallMode::Disabled);
QString bundledExtensionDirectory(const QString& executableDirectory);
QStringList installBundledExtensions(const QString& packagesDirectory,
                                     const QString& extensionsDirectory);
QByteArray extensionLibraryHash(const QString& path);
QByteArray defaultEnabledExtensionHash(const QString& path);
} // namespace litecode::extensions
