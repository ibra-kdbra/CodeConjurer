#include "switchbutton.h"

#include <QPainter>
#include <QPropertyAnimation>
#include <QRadialGradient>

namespace {

// Between the text and the edge of the widget.
constexpr int TEXT_MARGIN{ 6 };

} // namespace

SwitchButton::SwitchButton(QWidget *const parent)
    : QAbstractButton{ parent },
    CORNER_RADIUS{ 8.0 }, THUMB_RADIUS{ 14.5 }, SHADOW_ELEVATION{ 2.0 },
    indicatorHeight{ 36 }, indicatorMargin { 8, 8, 8, 8 },

    trackDisabledColor{ Qt::black }, thumbDisabledColor{ Qt::gray },
    trackDisabledOpacity{ 0.25 }, disabledTextOpacity { 0.25 },

    thumbPosAnimation{ new QPropertyAnimation(this, "thumbPosition", this) },
    _thumbPosition{ 0 },
    lastState{ false }
{
    setCursor(Qt::PointingHandCursor);
    setCheckable(true);
    // The focus frame is for keyboard users, a click does not need it.
    setFocusPolicy(Qt::TabFocus);

    thumbPosAnimation->setDuration(150);
    thumbPosAnimation->setEasingCurve(QEasingCurve::OutQuad);
}

SwitchButton::SwitchButton(const QString &text, QWidget *const parent)
    : SwitchButton{ parent }
{
    setText(text);
}

SwitchButton::SwitchButton(const QString &text, bool isThemeDark, QWidget *const parent)
    : SwitchButton{ text, parent }
{
    if (isThemeDark)
        setThemeDark();
    else setThemeLight();
}

void SwitchButton::setThemeLight()
{
    setTrackColor(TRACK_ON_COLOR_LIGHT, TRACK_OFF_COLOR_LIGHT);
    setThumbColor(THUMB_ON_COLOR_LIGHT, THUMB_OFF_COLOR_LIGHT);
}

void SwitchButton::setThemeDark()
{
    setTrackColor(TRACK_ON_COLOR_DARK, TRACK_OFF_COLOR_DARK);
    setThumbColor(THUMB_ON_COLOR_DARK, THUMB_OFF_COLOR_DARK);
}

void SwitchButton::setTrackColor(const QColor &trackOnColor, const QColor &trackOffColor)
{
    this->trackOnColor = trackOnColor;
    this->trackOffColor = trackOffColor;
    update();
}

void SwitchButton::setThumbColor(const QColor &thumbOnColor, const QColor &thumbOffColor)
{
    this->thumbOnColor = thumbOnColor;
    this->thumbOffColor = thumbOffColor;
    update();
}

QSize SwitchButton::sizeHint() const
{
    return QSize{ indicatorRect().width() + fontMetrics().horizontalAdvance(text()) + TEXT_MARGIN, indicatorHeight };
}

QRect SwitchButton::indicatorRect() const
{
    const auto w{ indicatorMargin.left()
                 + indicatorHeight
                 + indicatorMargin.right() };

    return QRect(isLeftToRight()? 0: width() - w, (height() - indicatorHeight) / 2, w, indicatorHeight);
}

QRect SwitchButton::textRect() const
{
    const auto w{ indicatorRect().width() };

    return isLeftToRight()?
               rect().marginsRemoved(QMargins(w, 0, 0, 0)):
               rect().marginsRemoved(QMargins(0, 0, w, 0));
}

void SwitchButton::paintEvent(QPaintEvent *const)
{
    QPainter p{ this };
    p.setPen(Qt::NoPen);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    const QRectF trackRect{ indicatorRect().marginsRemoved(indicatorMargin + QMargins(0, 2, 0, 2)) };
    const QPointF thumbCenter{ trackRect.center() + QPointF(thumbPosition() - thumbTravel() / 2.0, 0.0) };
    const qreal thumbRadius{ THUMB_RADIUS - SHADOW_ELEVATION - 1.0 };

    /* DRAW TRACK */
    p.setBrush(isEnabled()? (isChecked()? trackOnColor: trackOffColor): trackDisabledColor);
    p.setOpacity(isEnabled()? 1.0: trackDisabledOpacity);
    p.drawRoundedRect(trackRect, CORNER_RADIUS, CORNER_RADIUS);
    p.setOpacity(1.0);

    /* DRAW FOCUS */
    if (hasFocus()) {
        p.setPen(QPen(palette().color(QPalette::ButtonText), 1.0, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), CORNER_RADIUS, CORNER_RADIUS);
        p.setPen(Qt::NoPen);
    }

    /* DRAW SHADOW */
    const QPointF shadowCenter{ thumbCenter + QPointF(0.0, 1.0) };
    QRadialGradient shadow{ shadowCenter, THUMB_RADIUS };
    shadow.setColorAt(thumbRadius / THUMB_RADIUS - 0.1, QColor(0, 0, 0, 70));
    shadow.setColorAt(1.0, Qt::transparent);
    p.setBrush(shadow);
    p.drawEllipse(shadowCenter, THUMB_RADIUS, THUMB_RADIUS);

    /* DRAW THUMB */
    p.setBrush(isEnabled()? (isChecked()? thumbOnColor: thumbOffColor): thumbDisabledColor);
    p.drawEllipse(thumbCenter, thumbRadius, thumbRadius);

    /* DRAW TEXT */
    if (!text().isEmpty()) {
        p.setOpacity(isEnabled()? 1.0: disabledTextOpacity);
        p.setPen(palette().color(isEnabled()? QPalette::Active: QPalette::Disabled, QPalette::ButtonText));
        // Added Qt::TextHideMnemonic to prevent & from being interpreted as a mnemonic
        p.drawText(textRect(), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextHideMnemonic, text());
    }
}

void SwitchButton::nextCheckState()
{
    QAbstractButton::nextCheckState();
    checkStateSet();
}

void SwitchButton::checkStateSet()
{
    // Also called when setChecked() has not changed anything.
    if (isChecked() == lastState)
        return;
    lastState = isChecked();

    const int target{ lastState? thumbTravel(): 0 };
    thumbPosAnimation->stop();
    if (isVisible()) {
        thumbPosAnimation->setEndValue(target);
        thumbPosAnimation->start();
    } else {
        setThumbPosition(target);
    }
    emit stateChanged(lastState? Qt::Checked: Qt::Unchecked);
}

int SwitchButton::thumbTravel() const
{
    return indicatorMargin.left() + indicatorMargin.right() + 2;
}

void SwitchButton::setThumbPosition(const int &thumbPosition)
{
    this->_thumbPosition = thumbPosition;
    update();
    emit thumbPositionChanged();
}

int SwitchButton::thumbPosition() const
{
    return _thumbPosition;
}
