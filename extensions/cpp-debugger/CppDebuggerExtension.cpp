#include "extensions/ExtensionApi.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace {
using namespace litecode::extensions;
const QString debugType = QStringLiteral("lldb-dap");

DebugConfiguration configureLaunch(QJsonObject config, const QString& program,
                                   const QString& directory) {
    const auto executable = QFileInfo(QDir(directory).absoluteFilePath(program));
    if (!executable.isFile() || !executable.isExecutable())
        throw std::runtime_error("Select a compiled executable with debug symbols.");
    config.insert("program", executable.absoluteFilePath());
    config.insert("cwd", config.value("cwd").toString(executable.absolutePath()));
    return config;
}

class ConfigurationProvider final : public DebugConfigurationProvider {
  public:
    explicit ConfigurationProvider(Window& window) : window_(window) {}

    ProviderResult<QVector<DebugConfiguration>>
    provideDebugConfigurations(const std::optional<WorkspaceFolder>&, CancellationToken) override {
        return QVector<DebugConfiguration>{QJsonObject{
            {"name", "Launch C/C++ Program"}, {"type", debugType}, {"request", "launch"}}};
    }

    ProviderResult<DebugConfiguration>
    resolveDebugConfigurationWithSubstitutedVariables(const std::optional<WorkspaceFolder>& folder,
                                                      DebugConfiguration value,
                                                      CancellationToken token) override {
        if (token.isCancellationRequested())
            return DebugConfiguration(QJsonValue::Undefined);
        const auto config = value.toObject();
        if (config.value("request") != "launch")
            throw std::runtime_error("This C/C++ debugger supports launch configurations.");
        const auto directory = folder ? folder->uri.toLocalFile() : QDir::currentPath();
        const auto program = config.value("program").toString();
        if (!program.isEmpty())
            return configureLaunch(config, program, directory);

        OpenDialogOptions options;
        options.title = "Select a compiled C/C++ program";
        options.defaultUri = QUrl::fromLocalFile(directory);
        options.openLabel = "Debug";
        options.canSelectFiles = true;
        return window_.showOpenDialog(options).then(
            [config, directory,
             token](const std::optional<QVector<QUrl>>& selected) -> DebugConfiguration {
                if (token.isCancellationRequested() || !selected || selected->isEmpty())
                    return QJsonValue::Undefined;
                return configureLaunch(config, selected->first().toLocalFile(), directory);
            });
    }

  private:
    Window& window_;
};

class AdapterFactory final : public DebugAdapterDescriptorFactory {
  public:
    ProviderResult<DebugAdapterDescriptor>
    createDebugAdapterDescriptor(std::shared_ptr<DebugSession> session,
                                 std::optional<DebugAdapterExecutable>) override {
        const auto configuredPath = session->configuration().value("debuggerPath").toString();
        const auto executable =
            QStandardPaths::findExecutable(configuredPath.isEmpty() ? debugType : configuredPath);
        if (executable.isEmpty())
            throw std::runtime_error(
                "Install LLVM lldb-dap and add it to PATH, or set debuggerPath in launch.json.");
        return DebugAdapterDescriptor(DebugAdapterExecutable{executable, {}, {}});
    }
};

class CppDebuggerExtension final : public QObject, public Extension {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID LITECODE_EXTENSION_IID FILE "extension.json")
    Q_INTERFACES(litecode::extensions::Extension)

  public:
    void activate(ExtensionContext& context) override {
        auto provider = std::make_shared<ConfigurationProvider>(context.window());
        context.subscriptions.push_back(
            context.debug().registerDebugConfigurationProvider(debugType, provider));
        context.subscriptions.push_back(context.debug().registerDebugConfigurationProvider(
            debugType, provider, DebugConfigurationProviderTriggerKind::Dynamic));
        context.subscriptions.push_back(context.debug().registerDebugAdapterDescriptorFactory(
            debugType, std::make_shared<AdapterFactory>()));
    }
    void deactivate() override {}
};
} // namespace

#include "CppDebuggerExtension.moc"
