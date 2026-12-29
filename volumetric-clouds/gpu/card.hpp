// The graphics card without a window: for --render, --info and pictures that are saved.
#pragma once

#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <memory>

#include "renderer.hpp"
#include "run.hpp"

namespace nimbus {

// Tries in another process whether a connection to a display is possible, because Qt ends the program if it is not. No
// thread may run yet. The other process keeps its connection as long as this object lives: some X servers start anew when
// their last client leaves, and the program itself could not connect in this moment.
class DisplayTest {
public:
    DisplayTest();
    ~DisplayTest();
    DisplayTest(const DisplayTest&) = delete;
    DisplayTest& operator=(const DisplayTest&) = delete;
    bool isPassed() const { return isPassed_; }

private:
    int socket_ = -1;
    int child_ = -1;
    bool isPassed_ = false;
};

class Card : public PictureRenderer {
public:
    // Null with the reason in `problem`. There must be a QGuiApplication.
    static std::unique_ptr<Card> open(std::string& problem);
    ~Card() override;

    std::vector<Vec3> rows(const Scene& scene, int width, int height, int first, int last) override;
    std::string name() const override;
    std::string description();  // for --info
    GpuRenderer& renderer() { return *renderer_; }

private:
    Card() = default;
    bool begin(std::string& problem);

    QOffscreenSurface surface_;
    QOpenGLContext context_;
    std::unique_ptr<GpuRenderer> renderer_;
};

// What every surface of the program asks for.
QSurfaceFormat wantedFormat();

}  // namespace nimbus
