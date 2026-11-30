#include "CodexViewControls.h"
#include <QDateTime>
#include <QLocale>

namespace litecode::codex {
using namespace extensions;
using namespace view;

QJsonObject codexRateLimitBucket(const QJsonObject& limits) {
    const auto codex = limits.value("rateLimitsByLimitId").toObject().value("codex").toObject();
    return codex.isEmpty() ? limits.value("rateLimits").toObject() : codex;
}

NativeControl codexUsageLimitLayout(const CodexViewState& state) {
    const auto allowed = state.rateLimits.value("ordinaryUsageAllowed");
    auto card = control("codex.usageLimit", NativeControlKind::Column);
    card.visible = state.signedIn && allowed.isBool() && !allowed.toBool();
    card.appearance = NativeControlAppearance::Composer;
    card.margin = 12;
    if (!card.visible)
        return card;

    const auto limit = codexRateLimitBucket(state.rateLimits);
    qint64 reset = 0;
    for (const auto* key : {"primary", "secondary"}) {
        const auto window = limit.value(key).toObject();
        if (window.value("usedPercent").toInt() >= 100)
            reset = qMax(reset, window.value("resetsAt").toInteger());
    }
    const bool canUpgrade = state.planType == "free" || state.planType == "go" ||
                            state.planType == "plus" || state.planType == "pro";
    const bool canReset = state.rateLimits.value("rateLimitResetCredits")
                              .toObject().value("availableCount").toInt() > 0;
    QString message;
    if (reset > 0) {
        const auto time = QDateTime::fromSecsSinceEpoch(reset);
        const QLocale locale;
        const auto label = time.date() == QDate::currentDate()
                               ? locale.toString(time.time(), QLocale::ShortFormat)
                               : locale.toString(time, QLocale::ShortFormat);
        message = QString("Your rate limit resets at %1.").arg(label);
    }
    if (canReset)
        message += QString(message.isEmpty() ? "" : " ") + "You can use one of your reset credits.";
    auto title = control("codex.usageLimit.title", NativeControlKind::Label,
                         "You’re out of Codex messages");
    title.appearance = NativeControlAppearance::Heading;
    card.children = {title};
    if (!message.isEmpty()) {
        auto detail = control("codex.usageLimit.detail", NativeControlKind::Label, message);
        detail.appearance = NativeControlAppearance::Muted;
        card.children.append(detail);
    }
    auto actions = control("codex.usageLimit.actions", NativeControlKind::Row);
    actions.children.append(spacer("codex.usageLimit.leading"));
    if (canUpgrade) {
        auto upgrade = action("codex.usageLimit.upgrade", "Upgrade", "View ChatGPT plans");
        upgrade.buttonStyle = NativeButtonStyle::Primary;
        actions.children.append(upgrade);
    }
    if (canReset || state.resettingUsage) {
        auto resetAction = action("codex.usageLimit.resetUsage",
                                  state.resettingUsage ? "Resetting…" : "Reset usage",
                                  "Use one rate limit reset credit", !state.resettingUsage);
        resetAction.buttonStyle = NativeButtonStyle::Secondary;
        actions.children.append(resetAction);
    }
    if (actions.children.size() > 1) {
        actions.children.append(spacer("codex.usageLimit.trailing"));
        card.children.append(actions);
    }
    return card;
}
} // namespace litecode::codex
