#include "extensions/ExtensionApi.h"

namespace {
using namespace litecode::extensions;
const QString viewId = QStringLiteral("markdown.preview");

class MarkdownPreview final : public QObject, public NativeViewProvider {
  public:
    explicit MarkdownPreview(Window& window) : window_(window) {
        refresh_.setSingleShot(true);
        refresh_.setInterval(80);
        connect(&refresh_, &QTimer::timeout, this, &MarkdownPreview::render);
    }

    ProviderResult<void> resolveView(std::shared_ptr<NativeView> view,
                                     CancellationToken token) override {
        if (token.isCancellationRequested())
            return std::monostate{};
        view_ = std::move(view);
        disposed_ = view_->onDidDispose()([this](const std::monostate&) {
            refresh_.stop();
            view_.reset();
        });
        NativeControl preview;
        preview.id = "markdown.preview.document";
        preview.kind = NativeControlKind::Markdown;
        preview.stretch = 1;
        preview.accessibleName = "Markdown preview";
        preview.text = documentText();
        NativeControl root;
        root.id = "markdown.preview.root";
        root.children.append(std::move(preview));
        view_->setContent(root);
        return std::monostate{};
    }

    void documentChanged(const TextDocumentChangeEvent& event) {
        const auto editor = window_.activeTextEditor();
        if (view_ && editor && event.document->uri() == editor->document()->uri())
            refresh_.start();
    }

    void render() {
        if (view_)
            view_->setText("markdown.preview.document", documentText());
    }

  private:
    QString documentText() const {
        const auto editor = window_.activeTextEditor();
        if (!editor || editor->document()->languageId() != "markdown")
            return "Open a Markdown file to preview it.";
        const auto text = editor->document()->getText();
        // Leave room for JSON escaping within the native view transport limit.
        constexpr qsizetype previewCharacterLimit = 1024 * 1024;
        if (text.size() > previewCharacterLimit)
            return "This Markdown file is too large to preview.";
        return text;
    }

    Window& window_;
    QTimer refresh_;
    std::shared_ptr<NativeView> view_;
    Disposable disposed_;
};

class MarkdownExtension final : public QObject, public Extension {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID LITECODE_EXTENSION_IID FILE "extension.json")
    Q_INTERFACES(litecode::extensions::Extension)

  public:
    void activate(ExtensionContext& context) override {
        auto preview = std::make_shared<MarkdownPreview>(context.window());
        context.subscriptions.push_back(context.window().registerViewProvider(viewId, preview));
        context.subscriptions.push_back(context.window().onDidChangeActiveTextEditor()(
            [preview](const std::shared_ptr<TextEditor>&) { preview->render(); }));
        context.subscriptions.push_back(context.workspace().onDidChangeTextDocument()(
            [preview](const TextDocumentChangeEvent& event) { preview->documentChanged(event); }));
        context.subscriptions.push_back(context.commands().registerCommand(
            "markdown.showPreview", [&context](const QJsonArray&) {
                return context.commands().executeCommand(viewId + ".focus");
            }));
    }
    void deactivate() override {}
};
} // namespace

#include "MarkdownExtension.moc"
