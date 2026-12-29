#include "window/canvas.hpp"

#include <QApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cmath>

#include "window/style.hpp"

namespace algo {
namespace {

constexpr double kLargestScale = 6;
constexpr double kLargestFit = 1.4; // a small picture is not blown up more than this

QPointF placeOf(const QMouseEvent* event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->position();
#else
    return event->localPos();
#endif
}

} // namespace

Canvas::Canvas(QWidget* parent) : QWidget(parent), theme_(&allThemes().front()), picture_(std::make_shared<Picture>()) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    connect(&movement_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& value) { rebuild(between(before_, *picture_, value.toDouble())); });
    movement_.setStartValue(0.0);
    movement_.setEndValue(1.0);
    movement_.setEasingCurve(QEasingCurve::InOutQuad);
}

void Canvas::setTheme(const Theme& theme) {
    theme_ = &theme;
    rebuild(shown_);
}

void Canvas::showPicture(std::shared_ptr<const Picture> picture, std::vector<NodeMark> marks, int duration) {
    const bool samePicture = picture == picture_;
    before_ = shown_;
    movement_.stop();
    picture_ = std::move(picture);
    marks_ = std::move(marks);
    if (!samePicture) fitIfNothingIsVisible();
    // Many nodes would not move smoothly anyway.
    const bool moves = duration > 0 && !samePicture && picture_->nodes.size() <= kMostAnimated && isVisible();
    if (moves) {
        movement_.setDuration(duration);
        movement_.start();
    } else {
        rebuild(*picture_);
    }
}

void Canvas::rebuild(const Picture& picture) {
    if (&picture != &shown_) shown_ = picture;
    sketch_ = makeSketch(shown_, marks_, *theme_);
    updateView();
}

void Canvas::fit() {
    fitted_ = true;
    updateView();
}

void Canvas::fitIfNothingIsVisible() {
    if (fitted_) return;
    const double right = left_ + width() / scale_;
    const double bottom = top_ + height() / scale_;
    fitted_ = std::none_of(picture_->nodes.begin(), picture_->nodes.end(), [&](const PictureNode& node) {
        return node.x + node.width / 2 > left_ && node.x - node.width / 2 < right && node.y + node.height / 2 > top_ &&
               node.y - node.height / 2 < bottom;
    });
}

void Canvas::updateView() {
    if (fitted_) {
        const Rect& box = sketch_.bounds;
        const double width = std::max(1.0, box.right - box.left);
        const double height = std::max(1.0, box.bottom - box.top);
        scale_ = std::min({kLargestFit, this->width() / width, this->height() / height});
        left_ = (box.left + box.right) / 2 - this->width() / scale_ / 2;
        top_ = (box.top + box.bottom) / 2 - this->height() / scale_ / 2;
    }
    update();
    emit viewChanged();
}

void Canvas::zoom(double factor) { zoomAt(factor, QPointF(width() / 2.0, height() / 2.0)); }

void Canvas::zoomAt(double factor, const QPointF& anchor) {
    // The point under the anchor stays where it is.
    const double x = left_ + anchor.x() / scale_;
    const double y = top_ + anchor.y() / scale_;
    const Rect& box = sketch_.bounds;
    const double whole = std::min(width() / (box.right - box.left), height() / (box.bottom - box.top));
    scale_ = std::clamp(scale_ * factor, std::min(whole, 0.1), kLargestScale);
    left_ = x - anchor.x() / scale_;
    top_ = y - anchor.y() / scale_;
    fitted_ = false;
    updateView();
}

void Canvas::moveBy(const QPointF& distance) {
    // A part of the picture always stays visible, so that it cannot get lost.
    const Rect& box = sketch_.bounds;
    left_ = std::clamp(left_ - distance.x() / scale_, box.left - width() * 0.8 / scale_, box.right - width() * 0.2 / scale_);
    top_ = std::clamp(top_ - distance.y() / scale_, box.top - height() * 0.8 / scale_, box.bottom - height() * 0.2 / scale_);
    fitted_ = false;
    updateView();
}

int Canvas::nodeAt(const QPointF& place, int none) const {
    const double x = left_ + place.x() / scale_;
    const double y = top_ + place.y() / scale_;
    // The last one is on top.
    for (auto node = shown_.nodes.rbegin(); node != shown_.nodes.rend(); ++node)
        if (std::abs(x - node->x) <= node->width / 2 && std::abs(y - node->y) <= node->height / 2) return node->id;
    return none;
}

void Canvas::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), colourOf(theme_->canvas));
    painter.save();
    painter.scale(scale_, scale_);
    painter.translate(-left_, -top_);
    paintSketch(painter, sketch_, {left_, top_, left_ + width() / scale_, top_ + height() / scale_}, scale_);
    painter.restore();
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(colourOf(hasFocus() ? theme_->selection : theme_->emptyNode), hasFocus() ? 2 : 1));
    painter.drawRect(rect().adjusted(1, 1, -1, -1));
}

void Canvas::resizeEvent(QResizeEvent*) {
    fitIfNothingIsVisible();
    updateView();
}

void Canvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) return;
    pressed_ = true;
    dragging_ = false;
    pressPlace_ = lastPlace_ = placeOf(event);
}

void Canvas::mouseMoveEvent(QMouseEvent* event) {
    const QPointF place = placeOf(event);
    if (!pressed_) {
        const bool overNode = nodeAt(place, INT_MIN) != INT_MIN;
        setCursor(overNode ? Qt::PointingHandCursor : Qt::OpenHandCursor);
        return;
    }
    if (!dragging_ && (place - pressPlace_).manhattanLength() < QApplication::startDragDistance()) return;
    dragging_ = true;
    setCursor(Qt::ClosedHandCursor);
    moveBy(place - lastPlace_);
    lastPlace_ = place;
}

void Canvas::mouseReleaseEvent(QMouseEvent* event) {
    const bool click = pressed_ && !dragging_ && event->button() == Qt::LeftButton;
    pressed_ = dragging_ = false;
    setCursor(Qt::OpenHandCursor);
    if (!click) return;
    const int node = nodeAt(placeOf(event), INT_MIN);
    if (node != INT_MIN) emit nodeClicked(node);
}

void Canvas::wheelEvent(QWheelEvent* event) {
    event->accept();
    const QPoint angle = event->angleDelta();
    if (event->modifiers() & Qt::ControlModifier) {
        zoomAt(std::pow(1.2, angle.y() / 120.0), event->position());
        return;
    }
    const int node = nodeAt(event->position(), INT_MIN);
    if (node != INT_MIN && angle.y() != 0) {
        // Touch pads send many small steps; one notch of a wheel is 120.
        if ((wheelRest_ > 0) != (angle.y() > 0)) wheelRest_ = 0;
        bool used = false;
        wheelRest_ += angle.y();
        if (std::abs(wheelRest_) >= 120) {
            const int direction = wheelRest_ > 0 ? 1 : -1;
            wheelRest_ = 0;
            emit nodeTurned(node, direction, used);
        } else {
            used = keysForPage_;
        }
        if (used) return;
    }
    QPointF distance(angle.x() / 2.0, angle.y() / 2.0);
    if (event->modifiers() & Qt::ShiftModifier) distance = QPointF(distance.y(), distance.x());
    moveBy(distance);
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    const int code = event->key();
    const bool plain = (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    if (!plain) return QWidget::keyPressEvent(event);
    if (keysForPage_ && code >= Qt::Key_0 && code <= Qt::Key_9) {
        emit digitPressed(code - Qt::Key_0);
        return;
    }
    constexpr double step = 60;
    switch (code) {
    case Qt::Key_Left: keysForPage_ ? emit keyPressed(Key::Left) : moveBy({step, 0}); return;
    case Qt::Key_Right: keysForPage_ ? emit keyPressed(Key::Right) : moveBy({-step, 0}); return;
    case Qt::Key_Up: keysForPage_ ? emit keyPressed(Key::Up) : moveBy({0, step}); return;
    case Qt::Key_Down: keysForPage_ ? emit keyPressed(Key::Down) : moveBy({0, -step}); return;
    default: QWidget::keyPressEvent(event);
    }
}

bool Canvas::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip) {
        const QHelpEvent* help = static_cast<QHelpEvent*>(event);
        const int id = nodeAt(help->pos(), INT_MIN);
        const auto node = std::find_if(shown_.nodes.begin(), shown_.nodes.end(),
                                       [&](const PictureNode& candidate) { return candidate.id == id; });
        if (node == shown_.nodes.end() || node->tip.empty()) QToolTip::hideText();
        else QToolTip::showText(help->globalPos(), asRichText(toQt(node->tip)), this);
        return true;
    }
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) update();
    return QWidget::event(event);
}

} // namespace algo
