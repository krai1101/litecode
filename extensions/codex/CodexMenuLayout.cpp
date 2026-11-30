#include "CodexViewControls.h"
#include <QDateTime>
#include <QLocale>
namespace litecode::codex {
using namespace extensions;
using namespace view;
namespace {
NativeControl item(const QString& id, const QString& text, const QString& icon,
                   bool enabled = true) {
    auto result = action("codex.menu." + id, text, text, enabled);
    result.iconPath = icon.startsWith("icons/") || icon == "codex.svg" ? icon
                                                                     : "icons/" + icon + ".svg";
    return result;
}
NativeControl separator(const QString& id) {
    return control("codex.menu." + id, NativeControlKind::Separator);
}
} // namespace
QVector<NativeControl> codexConversationMenu(const CodexViewState& state) {
    auto copy = item("copy", "Copy", "copy");
    copy.children = {item("copyDeeplink", "Copy deeplink", "copy"),
                     item("copyMarkdown", "Copy as Markdown", "copy"),
                     item("copyWorkingDirectory", "Copy working directory", "copy",
                          !state.workspace.isEmpty())};
    return {item("rename", "Rename", "pencil", state.writable && !state.busy),
            separator("renameDivider"), copy, separator("archiveDivider"),
            item("archive", "Archive", "archive", state.writable && !state.busy)};
}
QVector<NativeControl> codexAccountMenu(const CodexViewState& state) {
    auto identity = control("codex.menu.identity", NativeControlKind::Label, state.accountLabel);
    identity.iconPath = "icons/circle-user-round.svg";
    auto kind = control("codex.menu.accountKind", NativeControlKind::Label, state.accountKind);
    kind.iconPath = "icons/settings.svg";
    kind.visible = state.signedIn && !state.accountKind.isEmpty();
    QVector<NativeControl> result{identity, kind, separator("accountDivider"),
            item("settings", "Codex settings", "codex.svg"),
            item("shortcuts", "Keyboard shortcuts", "keyboard"),
            separator("signOutDivider"),
            item(state.signedIn ? "signOut" : state.signingIn ? "cancelSignIn" : "signIn",
                 state.signedIn ? "Log out" : state.signingIn ? "Cancel sign-in" : "Sign in",
                 "log-out", !state.busy && !state.authBusy)};
    return result;
}
QVector<NativeControl> codexLocalMenu(const CodexViewState& state) {
    const QString prefix = "codex.localMenu.";
    auto local = action(prefix + "local", "Local", "Local");
    local.iconPath = "icons/laptop-minimal.svg";
    local.checked = true;
    QVector<NativeControl> result{
        control(prefix + "heading", NativeControlKind::Label, "Continue in"), local};

    const auto limits = codexRateLimitBucket(state.rateLimits);
    auto usage = control(prefix + "usage", NativeControlKind::Column);
    usage.iconPath = "icons/rotate-ccw-clock.svg";
    int remaining = 100;
    const QLocale locale;
    for (const auto* key : {"primary", "secondary"}) {
        const auto window = limits.value(key).toObject();
        const auto used = window.value("usedPercent");
        if (!used.isDouble())
            continue;
        const int available = 100 - qBound(0, used.toInt(), 100);
        remaining = qMin(remaining, available);
        const auto minutes = window.value("windowDurationMins").toInteger();
        const auto name = minutes == 10080 ? QString("Weekly")
                          : minutes <= 0 ? (QString(key) == "primary" ? "Primary" : "Secondary")
                          : minutes % 60 == 0 ? QString::number(minutes / 60) + "h"
                                              : QString::number(minutes) + "m";
        const auto reset = window.value("resetsAt").toInteger();
        auto detail = QString::number(available) + "%";
        if (reset > 0) {
            const auto time = QDateTime::fromSecsSinceEpoch(reset);
            detail += "  " + (time.date() == QDate::currentDate()
                                  ? locale.toString(time.time(), QLocale::ShortFormat)
                                  : locale.toString(time.date(), "MMM d"));
        }
        usage.children.append(control(prefix + key, NativeControlKind::Label, name + '\t' + detail));
    }
    if (usage.children.isEmpty())
        return result;
    usage.text = QString("Usage remaining %1%").arg(remaining);
    const auto link = [&prefix](const QString& id, const QString& label) {
        auto entry = action(prefix + id, label, label);
        entry.iconPath = "icons/external-link.svg";
        entry.appearance = NativeControlAppearance::Plain;
        return entry;
    };
    if (state.planType == "plus")
        usage.children.append(link("upgrade", "Upgrade to Pro"));
    usage.children.append(link("learnUsage", "Learn more"));
    result.append(control(prefix + "divider", NativeControlKind::Separator));
    result.append(usage);
    return result;
}
} // namespace litecode::codex
