#include "view.hpp"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QWheelEvent>

#include "card.hpp"

namespace nimbus {
namespace {

constexpr int shortestPause = 10;  // milliseconds between two pictures

const char* const helpTable = R"(<table cellpadding="3">
<tr><td><b>Mouse</b></td><td>drag with the left button to look around</td></tr>
<tr><td><b>W A S D</b></td><td>fly forwards, left, backwards, right</td></tr>
<tr><td><b>Space, Ctrl or C</b></td><td>fly up and down</td></tr>
<tr><td><b>Shift</b></td><td>twice as fast</td></tr>
<tr><td><b>Mouse wheel</b></td><td>change the speed</td></tr>
<tr><td><b>R</b></td><td>camera back to its start</td></tr>
<tr><td><b>P, T</b></td><td>clouds move or stand still, sun travels or stands still</td></tr>
<tr><td><b>Tab</b></td><td>hide or show the settings</td></tr>
<tr><td><b>Ctrl+Z, Ctrl+Y</b></td><td>undo and redo changes of settings</td></tr>
<tr><td><b>Ctrl+O, Ctrl+S</b></td><td>open and save a preset</td></tr>
<tr><td><b>Ctrl+P</b></td><td>save the picture</td></tr>
<tr><td><b>F1 or ?</b></td><td>this table</td></tr>
</table>W A S D stand for the places of the keys, whatever is printed on them.<br>In the panel a double click on a name gives the start value back.)";

// The place of a key on the keyboard, as numbered under X11 and Wayland, or the letter elsewhere.
std::optional<Flight::Way> wayOf(const QKeyEvent& event) {
    const QString platform = QGuiApplication::platformName();
    if (event.nativeScanCode() != 0 && (platform == "xcb" || platform.startsWith("wayland"))) {
        switch (event.nativeScanCode()) {
            case 25: return Flight::Way::Forwards;
            case 38: return Flight::Way::Left;
            case 39: return Flight::Way::Backwards;
            case 40: return Flight::Way::Right;
            case 54: return Flight::Way::Down;
            default: break;
        }
    } else {
        switch (event.key()) {
            case Qt::Key_W: return Flight::Way::Forwards;
            case Qt::Key_A: return Flight::Way::Left;
            case Qt::Key_S: return Flight::Way::Backwards;
            case Qt::Key_D: return Flight::Way::Right;
            case Qt::Key_C: return Flight::Way::Down;
            default: break;
        }
    }
    if (event.key() == Qt::Key_Space) return Flight::Way::Up;
    if (event.key() == Qt::Key_Control) return Flight::Way::Down;
    return std::nullopt;
}

}  // namespace

View::View(State& state, Supply& supply, QWidget* parent) : QOpenGLWidget(parent), state_(state), supply_(supply), hint_(new QLabel(this)), help_(new QLabel(this)) {
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(160, 120);
    setCursor(Qt::OpenHandCursor);
    for (QLabel* const label : {hint_, help_}) {
        label->setStyleSheet("background: rgba(10, 16, 28, 190); color: white; padding: 8px; border-radius: 6px");
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setWordWrap(true);
        label->hide();
    }
    help_->setObjectName("help");
    hint_->setObjectName("hint");
    pause_.setSingleShot(true);
    lastReport_.setSingleShot(true);
    lastReport_.setInterval(700);
    connect(&pause_, &QTimer::timeout, this, &View::advance);
    connect(&lastReport_, &QTimer::timeout, this, &View::report);
    connect(this, &QOpenGLWidget::frameSwapped, this, [this] {
        if (isBusy() && !pause_.isActive()) pause_.start(static_cast<int>(std::max<qint64>(1, shortestPause - clock_.elapsed())));
    });
    connect(&state_, &State::changed, this, [this] {
        isDirty_ = true;
        update();
    });
    clock_.start();
    sinceReport_.start();
}

View::~View() {
    disconnect(goodbye_);
    makeCurrent();
    renderer_.reset();
    doneCurrent();
}

// --- Time ---

bool View::cloudsMove() const { return cloudsPlay_ && (state_.settings()[Id::WindSpeed] > 0 || state_.settings()[Id::WindDetailSpeed] > 0); }

// The next picture follows from the passing of time.
void View::advance() {
    const double seconds = std::min(Flight::longestStep, static_cast<double>(clock_.restart()) / 1000);
    if (moves()) {
        Settings next = state_.settings();
        if (cloudsMove()) {
            const double time = next[Id::Time] + seconds;
            next.set(Id::Time, time > settingOf(Id::Time).largest ? 0 : std::round(time * 1000) / 1000);
        }
        if (sunPlays_) moveSun(next, seconds * sunSpeed);
        if (flight_.isMoving()) {
            flight_.step(next, seconds);
            sinceCamera_.start();
            if (parts_.field) {
                // The picture shows the camera above the ground; the numbers say the same.
                const Ground ground(parts_.field, next[Id::TerrainLevel], next[Id::TerrainHeight], next[Id::TerrainExtent]);
                const double lowest = Workshop::lowestEye(ground, next[Id::CameraX], next[Id::CameraZ]);
                if (next[Id::CameraY] < lowest) next.set(Id::CameraY, std::ceil(lowest * 1e4) / 1e4);
            }
        }
        state_.move(next);
    }
    update();
}

void View::wake() {
    if (!pause_.isActive()) clock_.restart();
    update();
}

void View::playClouds(bool play) {
    cloudsPlay_ = play;
    wake();
}
void View::playSun(bool play) {
    sunPlays_ = play;
    wake();
}
void View::setQuality(int perPixel) {
    quality_.choose(perPixel);
    isDirty_ = true;
    update();
}
void View::partsChanged() {
    parts_ = supply_.parts();
    isDirty_ = true;
    update();
}

// --- Drawing ---

void View::initializeGL() {
    QString problem = QString::fromStdString(problemWith(*context()));
    if (problem.isEmpty()) {
        try {
            renderer_ = std::make_unique<GpuRenderer>(*context());
        } catch (const std::runtime_error& error) {
            problem = error.what();
        }
    }
    if (!problem.isEmpty()) {
        emit failed(problem);
        return;
    }
    goodbye_ = connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, [this] {
        makeCurrent();
        renderer_.reset();
        doneCurrent();
    });
    isDirty_ = true;
}

void View::paintGL() {
    QOpenGLFunctions* const gl = context()->functions();
    // The size in pixels of the screen, with every scaling of the display.
    int port[4] = {0, 0, 0, 0};
    gl->glGetIntegerv(GL_VIEWPORT, port);
    if (!renderer_ || !parts_.isComplete() || port[2] < 1 || port[3] < 1) {
        gl->glClearColor(0.35F, 0.5F, 0.7F, 1);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    QString problem;
    try {
        draw(port[2], port[3]);
    } catch (const std::runtime_error& error) {
        problem = error.what();
        isDirty_ = refines_ = false;
    }
    if (checks_ && problem.isEmpty())
        if (const std::string errors = renderer_->errors(); !errors.empty()) problem = QString("OpenGL reports %1").arg(QString::fromStdString(errors));
    if (!problem.isEmpty() && !problems_.contains(problem)) {
        problems_ += problem + "\n";
        emit notice(problem);
    }
    for (const std::string& note : renderer_->takeNotes()) emit notice(QString::fromStdString(note));
    ++pictures_;
    if (sinceReport_.elapsed() >= 500) report();
    lastReport_.start();
}

void View::draw(int width, int height) {
    using Clouds = GpuRenderer::Clouds;
    const auto framebuffer = static_cast<unsigned>(defaultFramebufferObject());
    if (isDirty_) {
        renderer_->setScene(Workshop::assemble(state_.settings(), parts_.shape, parts_.detail, parts_.field));
        renderer_->drawBehind(width, height);
        const bool cameraMoves = flight_.isMoving() || (sinceCamera_.isValid() && sinceCamera_.elapsed() < 300);
        shownPixels_ = quality_.perPixel(cameraMoves);
        renderer_->drawClouds(Clouds::Quick, width, height, shownPixels_, 0, renderer_->cloudRows(height, shownPixels_));
        shown_ = Clouds::Quick;
        isDirty_ = false;
        // A picture that stands still becomes as fine as possible, unless the user has chosen something else.
        refines_ = shownPixels_ > 1 && quality_.chosen() == 0;
        nextRow_ = 0;
    } else if (refines_) {
        const int rows = quality_.rowsAtOnce(height);
        if (renderer_->drawClouds(Clouds::Fine, width, height, 1, nextRow_, rows)) {
            refines_ = false;
            shown_ = Clouds::Fine;
        }
        nextRow_ += rows;
    }
    renderer_->compose(shown_, framebuffer, width, height);
    quality_.measured(renderer_->takeFullCloudTime());
}

void View::report() {
    const qint64 passed = sinceReport_.restart();
    const double rate = 1000.0 * (pictures_ - picturesBefore_) / static_cast<double>(std::max<qint64>(1, passed));
    picturesBefore_ = pictures_;
    const QString speed = isBusy() ? QString("%1 pictures/s").arg(rate, 0, 'f', rate < 10 ? 1 : 0) : QString("stands still");
    const int percent = shown_ == GpuRenderer::Clouds::Fine ? 100 : 100 / shownPixels_;
    const double time = renderer_ ? renderer_->cloudTime() : -1;
    emit status(QString("%1    clouds: %2 % of the pixels per axis, %3    flying: %4 units/s")
                    .arg(speed)
                    .arg(percent)
                    .arg(time < 0 ? QString("time not known") : QString("%1 ms").arg(time, 0, 'f', 1))
                    .arg(flight_.speed(), 0, 'g', 3));
}

// --- Texts in the picture ---

void View::showText(QLabel* label, const QString& text) {
    label->setText(text);
    label->setVisible(!text.isEmpty());
    placeTexts();
}
void View::showHelp(bool isShown) { showText(help_, isShown ? QString(helpTable) : QString()); }

void View::placeTexts() {
    const auto fit = [&](QLabel* label, int widest) {
        if (label->text().isEmpty()) return;  // a label without text has no height for a width
        label->setFixedWidth(std::min(std::max(100, width() - 20), widest));
        label->setFixedHeight(std::min(label->heightForWidth(label->width()), std::max(20, height() - 10)));
    };
    fit(hint_, 620);
    fit(help_, 520);
    hint_->move((width() - hint_->width()) / 2, height() - hint_->height() - 12);
    help_->move((width() - help_->width()) / 2, (height() - help_->height()) / 2);
}

void View::resizeEvent(QResizeEvent* event) {
    QOpenGLWidget::resizeEvent(event);
    placeTexts();
}

// --- Input ---

bool View::key(QKeyEvent* event, bool isDown) {
    const bool isShift = event->key() == Qt::Key_Shift;
    const std::optional<Flight::Way> way = wayOf(*event);
    if (!way && !isShift) return false;
    if (event->isAutoRepeat()) return true;
    const bool isControl = event->key() == Qt::Key_Control;
    const bool isLetter = way && !isControl && *way != Flight::Way::Up;
    // Together with Ctrl or Alt a letter is a command. Letting go always counts.
    if (isDown && isLetter && (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && !flight_.isMoving()) return false;
    if (isControl) {
        heightBefore_.reset();
        if (isDown && !flight_.isMoving()) heightBefore_ = state_.settings()[Id::CameraY];
    }
    if (isShift)
        flight_.hurry(isDown);
    else
        flight_.press(*way, isDown);
    if (isDown && way) hint_->hide();
    wake();
    return true;
}

void View::releaseKeys() {
    flight_.releaseAll();
    heightBefore_.reset();
}

void View::commandStarts() {
    if (!heightBefore_) return;
    Settings next = state_.settings();
    if (*heightBefore_ - next[Id::CameraY] < longestPress * flight_.speed()) {
        next.set(Id::CameraY, *heightBefore_);
        state_.move(next);
    }
    releaseKeys();
}

void View::keyBefore(const QKeyEvent& event) {
    const bool isModifier = event.key() == Qt::Key_Control || event.key() == Qt::Key_Shift || event.key() == Qt::Key_Alt || event.key() == Qt::Key_Meta;
    if ((event.modifiers() & Qt::ControlModifier) && !isModifier && !wayOf(event)) commandStarts();
}

void View::keyPressEvent(QKeyEvent* event) {
    if (!key(event, true)) QOpenGLWidget::keyPressEvent(event);
}
void View::keyReleaseEvent(QKeyEvent* event) {
    if (!key(event, false)) QOpenGLWidget::keyReleaseEvent(event);
}
void View::focusOutEvent(QFocusEvent* event) {
    releaseKeys();
    QOpenGLWidget::focusOutEvent(event);
}

void View::mousePressEvent(QMouseEvent* event) { mouse_ = event->position(); }

void View::mouseMoveEvent(QMouseEvent* event) {
    if (!(event->buttons() & Qt::LeftButton)) return;
    const QPointF moved = event->position() - mouse_;
    mouse_ = event->position();
    Settings next = state_.settings();
    Flight::turn(next, moved.x(), moved.y());
    sinceCamera_.start();
    hint_->hide();
    state_.move(next);
}

void View::wheelEvent(QWheelEvent* event) {
    flight_.changeSpeed(event->angleDelta().y() / 120.0);
    report();
    event->accept();
}

}  // namespace nimbus
