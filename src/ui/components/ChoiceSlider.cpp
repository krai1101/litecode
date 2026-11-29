#include "ui/components/ChoiceSlider.h"
#include "ui/Theme.h"
#include "ui/ThemedIcon.h"
#include "ui/components/IconLabelButton.h"
#include "ui/components/PopupSurface.h"
#include <QAbstractItemModel>
#include <QApplication>
#include <QDialog>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyleOptionSlider>
#include <QVBoxLayout>
#include <QtMath>
namespace litecode::ui::components {
namespace {
class EffortTrack final : public QSlider {
  public:
    explicit EffortTrack(QWidget* parent) : QSlider(Qt::Horizontal, parent) {}

  protected:
    void paintEvent(QPaintEvent*) override {
        QStyleOptionSlider option;
        initStyleOption(&option);
        const auto groove =
            style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        const auto handle =
            style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        if (groove.isEmpty() || handle.isEmpty())
            return;
        const auto tokens = Theme::tokens(qApp->property("litecodeDarkTheme").toBool());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        constexpr qreal trackHeight = 20;
        const QRectF track(groove.x(), (height() - trackHeight) / 2, groove.width(), trackHeight);
        const QPointF thumb(QRectF(handle).center().x(), track.center().y());
        QPainterPath shape;
        shape.addRoundedRect(track, track.height() / 2, track.height() / 2);
        painter.fillPath(shape, tokens.hover);
        painter.save();
        painter.setClipPath(shape);
        const auto origin = option.upsideDown ? track.right() : track.left();
        painter.fillRect(QRectF(QPointF(origin, track.top()), QPointF(thumb.x(), track.bottom()))
                             .normalized(),
                         tokens.accent);
        painter.restore();

        auto inactiveTick = tokens.mutedForeground;
        inactiveTick.setAlphaF(.55f);
        auto activeTick = tokens.onAccent;
        activeTick.setAlphaF(.55f);
        painter.setPen(Qt::NoPen);
        const auto span = qMax(0, groove.width() - handle.width());
        const auto steps = qMin(12, maximum() - minimum());
        for (int step = 0; step <= steps; ++step) {
            const auto offset = steps > 0 ? qreal(step) * span / steps : span / 2.0;
            const auto x = groove.left() + handle.width() / 2.0 + offset;
            painter.setBrush((option.upsideDown ? x >= thumb.x() : x <= thumb.x())
                                 ? activeTick
                                 : inactiveTick);
            painter.drawEllipse(QPointF(x, track.center().y()), 1.75, 1.75);
        }
        painter.setBrush(tokens.inputSurface);
        painter.setPen(QPen(isEnabled() ? tokens.accent : tokens.inputBorder, 1.5));
        painter.drawEllipse(thumb, 10.5, 10.5);
    }
};
} // namespace
ChoiceSlider::ChoiceSlider(QWidget* parent) : ComboBox(parent) {
    setChevronVisible(false);
    choicePopup_ = new QDialog(this);
    PopupSurface::configureDialog(*choicePopup_);
    choicePopup_->setObjectName("choiceSliderPopup");
    choicePopup_->installEventFilter(this);
    auto* outer = new QVBoxLayout(choicePopup_);
    outer->setContentsMargins(8, 8, 8, 8);
    auto* surface = new PopupSurface(choicePopup_);
    surface->setProperty("choicePopupSurface", true);
    outer->addWidget(surface);
    surface->contentLayout()->setContentsMargins(12, 10, 12, 8);
    surface->contentLayout()->setSpacing(8);
    auto* header = new QHBoxLayout;
    leading_ = new QWidget(surface);
    leading_->setMinimumWidth(24);
    leadingLayout_ = new QHBoxLayout(leading_);
    leadingLayout_->setContentsMargins(0, 0, 0, 0);
    header->addWidget(leading_);
    auto* labels = new QVBoxLayout;
    labels->setSpacing(2);
    title_ = new QLabel(surface);
    title_->setProperty("uiComponent", "choiceTitle");
    description_ = new QLabel(surface);
    description_->setTextFormat(Qt::PlainText);
    description_->setProperty("uiComponent", "choiceDescription");
    title_->setTextFormat(Qt::PlainText);
    title_->setAlignment(Qt::AlignCenter);
    description_->setAlignment(Qt::AlignCenter);
    labels->addWidget(title_);
    labels->addWidget(description_);
    context_ = new QWidget(surface);
    contextLayout_ = new QHBoxLayout(context_);
    contextLayout_->setContentsMargins(0, 0, 0, 0);
    contextLayout_->setAlignment(Qt::AlignHCenter);
    labels->addWidget(context_);
    header->addLayout(labels, 1);
    reset_ = new IconButton(surface);
    reset_->setObjectName("choiceSliderReset");
    reset_->setFixedSize(24, 24);
    reset_->setAccessibleName(tr("Reset to default"));
    setThemedIcon(reset_, ":/icons/refresh.svg");
    header->addWidget(reset_);
    surface->contentLayout()->addLayout(header);
    slider_ = new EffortTrack(surface);
    slider_->setObjectName("choiceSlider");
    slider_->setProperty("uiComponent", "choiceSlider");
    slider_->setPageStep(1);
    slider_->setSingleStep(1);
    slider_->setMinimumHeight(30);
    slider_->setCursor(Qt::PointingHandCursor);
    slider_->installEventFilter(this);
    surface->contentLayout()->addWidget(slider_);
    connect(reset_, &QAbstractButton::clicked, this, [this] { choose(defaultIndex_); });
    connect(this, &QComboBox::currentIndexChanged, this, [this] { synchronize(); });
    connect(slider_, &QSlider::valueChanged, this, [this](int index) {
        title_->setText(itemText(index));
        if (!synchronizing_ && !slider_->isSliderDown())
            choose(index);
    });
    connect(slider_, &QSlider::sliderReleased, this, [this] { choose(slider_->value()); });
}
QWidget* ChoiceSlider::popupWidget() const { return choicePopup_; }
QWidget* ChoiceSlider::leadingActionsParent() const { return leading_; }
QHBoxLayout* ChoiceSlider::leadingActionsLayout() const { return leadingLayout_; }
QWidget* ChoiceSlider::contextActionsParent() const { return context_; }
QHBoxLayout* ChoiceSlider::contextActionsLayout() const { return contextLayout_; }
QString ChoiceSlider::displayText() const {
    return description_->text().isEmpty() ? currentText()
                                          : description_->text() + " " + currentText();
}
QSize ChoiceSlider::sizeHint() const {
    auto size = ComboBox::sizeHint();
    size.setWidth(compactCaption_ ? minimumSizeHint().width() : captionWidth());
    return size;
}
QSize ChoiceSlider::minimumSizeHint() const {
    auto size = QComboBox::minimumSizeHint();
    size.setWidth(28);
    return size;
}
int ChoiceSlider::captionWidth() const {
    return qCeil(QFontMetricsF(font()).horizontalAdvance(displayText())) + 2 * CaptionLeftInset;
}
void ChoiceSlider::setCaptionBudget(QWidget* row) {
    if (captionBudget_ == row)
        return;
    if (captionBudget_)
        captionBudget_->removeEventFilter(this);
    captionBudget_ = row;
    if (row)
        row->installEventFilter(this);
    updateCaptionBudget();
}
void ChoiceSlider::updateCaptionBudget() {
    auto* layout = captionBudget_ ? captionBudget_->layout() : nullptr;
    const bool compact =
        layout && layout->sizeHint().width() - sizeHint().width() + captionWidth() >
                      captionBudget_->contentsRect().width();
    if (compact != compactCaption_) {
        compactCaption_ = compact;
        updateGeometry();
        update();
    }
}
void ChoiceSlider::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    paintCaptionHover(painter);
    const auto caption = displayText();
    const auto bounds = rect().adjusted(CaptionLeftInset, 0, -CaptionLeftInset, 0);
    const auto group = isEnabled() ? palette().currentColorGroup() : QPalette::Disabled;
    const auto ink = palette().color(group, QPalette::Text);
    if (!compactCaption_ && QFontMetricsF(painter.font()).horizontalAdvance(caption) <= bounds.width()) {
        painter.setPen(ink);
        painter.drawText(bounds, Qt::AlignRight | Qt::AlignVCenter, caption);
        return;
    }
    auto icon = itemIcon(currentIndex());
    if (icon.isNull())
        icon = itemIcon(0);
    if (icon.isNull())
        icon = IconLabelButton::themeIcon("lightbulb-compact", ink);
    const auto extent = iconSize().boundedTo(QSize(16, 16));
    const QRect iconRect(bounds.right() + 1 - extent.width(),
                         (height() - extent.height()) / 2, extent.width(), extent.height());
    icon.paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
}
void ChoiceSlider::setDescription(const QString& text) {
    description_->setText(text);
    synchronize();
    updateGeometry();
    update();
}
void ChoiceSlider::setDefaultIndex(int index) {
    defaultIndex_ = index;
    synchronize();
}
void ChoiceSlider::synchronize() {
    synchronizing_ = true;
    const QSignalBlocker block(slider_);
    slider_->setRange(0, qMax(0, count() - 1));
    slider_->setValue(qBound(0, currentIndex(), qMax(0, count() - 1)));
    slider_->setEnabled(count() > 1);
    title_->setText(currentText());
    slider_->setAccessibleName(currentText());
    reset_->setEnabled(defaultIndex_ >= 0 && defaultIndex_ < count() &&
                       currentIndex() != defaultIndex_);
    if (auto* item = contextLayout_->itemAt(0)) {
        if (auto* selector = qobject_cast<QComboBox*>(item->widget())) {
            selector->ensurePolished();
            selector->setFixedWidth(qBound(
                60, selector->fontMetrics().horizontalAdvance(selector->currentText()) + 32, 220));
        }
    }
    context_->setVisible(contextLayout_->count() > 0);
    description_->setVisible(contextLayout_->count() == 0 && !description_->text().isEmpty());
    synchronizing_ = false;
}
void ChoiceSlider::choose(int index) {
    if (index < 0 || index >= count() ||
        !(model()->index(index, modelColumn()).flags() & Qt::ItemIsEnabled))
        return;
    setCurrentIndex(index);
    synchronize();
    emit activated(index);
    emit textActivated(currentText());
}
void ChoiceSlider::showPopup() {
    if (choicePopup_->isVisible()) {
        hidePopup();
        return;
    }
    if (count() == 0)
        return;
    synchronize();
    choicePopup_->ensurePolished();
    choicePopup_->layout()->activate();
    const auto minimum = choicePopup_->minimumSizeHint();
    choicePopup_->setGeometry(PopupSurface::anchoredGeometry(
        *this, QSize(qMax(284, minimum.width()), qMax(112, minimum.height())), true, true,
        Qt::AlignRight));
    choicePopup_->show();
    slider_->setFocus(Qt::PopupFocusReason);
}
void ChoiceSlider::hidePopup() {
    choicePopup_->hide();
    ComboBox::hidePopup();
}
bool ChoiceSlider::eventFilter(QObject* watched, QEvent* event) {
    if (watched == choicePopup_ && event->type() == QEvent::Hide)
        QComboBox::hidePopup();
    if (watched == captionBudget_ &&
        (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest))
        updateCaptionBudget();
    if (watched == slider_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            hidePopup();
            return true;
        }
        if (key->key() == Qt::Key_Enter || key->key() == Qt::Key_Return) {
            choose(slider_->value());
            hidePopup();
            return true;
        }
    }
    return ComboBox::eventFilter(watched, event);
}
} // namespace litecode::ui::components
