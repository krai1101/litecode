#include "extensions/ExtensionApi.h"

#include <QObject>

// The fixture is only read through QPluginLoader::metaData().
class BundledUpdateExtension final : public QObject {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID LITECODE_EXTENSION_IID FILE "bundled-update-extension.json")
};

#include "BundledUpdateExtension.moc"
