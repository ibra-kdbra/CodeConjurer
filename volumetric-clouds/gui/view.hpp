// The picture in the window, and flying through it.
#pragma once

#include <QElapsedTimer>
#include <QLabel>
#include <QOpenGLWidget>
#include <QTimer>
#include <memory>
#include <optional>

#include "flight.hpp"
#include "quality.hpp"
#include "renderer.hpp"
#include "state.hpp"
#include "supply.hpp"

namespace nimbus {

class View : public QOpenGLWidget {
    Q_OBJECT

public:
    View(State& state, Supply& supply, QWidget* parent = nullptr);
    ~View() override;

    // The keys of the camera; also for keys that another widget did not want. Returns false for other keys.
    bool key(QKeyEvent* event, bool isDown);
    void releaseKeys();
    // Ctrl also flies down. If it was only pressed for a command, the camera goes back to where it was; after so many seconds
    // on the way it was meant for flying. That is measured by the way, because a slow picture can delay the command.
    void commandStarts();
    // The same if this key together with Ctrl can only be a command, also one that does nothing at the moment.
    void keyBefore(const QKeyEvent& event);
    static constexpr double longestPress = 1;
    void showHint(const QString& text) { showText(hint_, text); }
    void showHelp(bool isShown);
    bool helpIsShown() const { return help_->isVisible(); }

    void playClouds(bool play);
    void playSun(bool play);
    void setQuality(int perPixel);  // 0: automatic
    void partsChanged();            // there is something new in the supply

    const Flight& flight() const { return flight_; }
    // Something changes by itself, or the picture still becomes finer.
    bool isBusy() const { return moves() || (isDirty_ || refines_); }
    int pictures() const { return pictures_; }  // that were drawn since the start
    // Asks OpenGL for errors after each picture; always done in debug builds.
    void checkErrors(bool check) { checks_ = check; }
    const QString& problems() const { return problems_; }

    static constexpr double sunSpeed = 6;  // degrees per second, a day in one minute

signals:
    void status(const QString& text);
    void notice(const QString& text);
    void failed(const QString& reason);  // OpenGL cannot be used at all

protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int, int) override { isDirty_ = true; }
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    bool cloudsMove() const;
    bool moves() const { return flight_.isMoving() || cloudsMove() || sunPlays_; }
    void wake();
    void advance();
    void draw(int width, int height);
    void report();
    void showText(QLabel* label, const QString& text);
    void placeTexts();

    State& state_;
    Supply& supply_;
    std::unique_ptr<GpuRenderer> renderer_;
    QMetaObject::Connection goodbye_;
    Flight flight_;
    Quality quality_;
    Parts parts_;

    bool cloudsPlay_ = true;
    bool sunPlays_ = false;
    QElapsedTimer clock_;  // since the last movement
    QTimer pause_;         // before the next picture
    QPointF mouse_;
    QElapsedTimer sinceCamera_;
    std::optional<double> heightBefore_;  // of the camera, while only Ctrl is held

    // The present picture
    bool isDirty_ = true;     // it does not fit to the settings
    bool refines_ = false;    // the clouds with all pixels are not complete yet
    int nextRow_ = 0;         // of them
    int shownPixels_ = 1;     // perPixel of the quick clouds
    GpuRenderer::Clouds shown_ = GpuRenderer::Clouds::Quick;

    int pictures_ = 0;
    int picturesBefore_ = 0;  // at the last report
    QElapsedTimer sinceReport_;
    QTimer lastReport_;       // after the last picture
#ifdef NDEBUG
    bool checks_ = false;
#else
    bool checks_ = true;
#endif
    QString problems_;

    QLabel* hint_;
    QLabel* help_;
};

}  // namespace nimbus
