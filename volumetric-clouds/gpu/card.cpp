#include "card.hpp"

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <QGuiApplication>
#include <QOpenGLFunctions>
#include <cerrno>
#include <iostream>

namespace nimbus {

QSurfaceFormat wantedFormat() {
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    return format;
}

DisplayTest::DisplayTest() {
    int ends[2];
    std::cout.flush();
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) != 0 || (child_ = fork()) < 0) {
        isPassed_ = true;  // then Qt has to find out
        return;
    }
    char byte = 'y';
    if (child_ == 0) {
        close(ends[0]);
        // Its messages and its core file are of no use.
        const rlimit none{0, 0};
        setrlimit(RLIMIT_CORE, &none);
        const int nothing = open("/dev/null", O_WRONLY);
        if (nothing >= 0) dup2(nothing, STDERR_FILENO);
        int argc = 1;
        char name[] = "volumetric-clouds";
        char* argv[] = {name, nullptr};
        const QGuiApplication application(argc, argv);
        if (write(ends[1], &byte, 1) == 1)
            while (read(ends[1], &byte, 1) < 0 && errno == EINTR) {  // until the other end is closed
            }
        _exit(0);
    }
    close(ends[1]);
    socket_ = ends[0];
    ssize_t count = 0;
    while ((count = read(socket_, &byte, 1)) < 0 && errno == EINTR) {
    }
    isPassed_ = count == 1;
}

DisplayTest::~DisplayTest() {
    if (socket_ >= 0) close(socket_);
    if (child_ > 0)
        while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR) {
        }
}

std::unique_ptr<Card> Card::open(std::string& problem) {
    std::unique_ptr<Card> card(new Card);
    if (!card->begin(problem)) return nullptr;
    return card;
}

bool Card::begin(std::string& problem) {
    context_.setFormat(wantedFormat());
    surface_.setFormat(wantedFormat());
    surface_.create();
    if (!context_.create() || !surface_.isValid() || !context_.makeCurrent(&surface_)) {
        problem = "OpenGL cannot be used on this display";
        return false;
    }
    problem = problemWith(context_);
    if (!problem.empty()) return false;
    try {
        renderer_ = std::make_unique<GpuRenderer>(context_);
    } catch (const std::runtime_error& error) {
        problem = error.what();
        return false;
    }
    return true;
}

Card::~Card() {
    if (renderer_ && context_.makeCurrent(&surface_)) renderer_.reset();
    context_.doneCurrent();
}

std::vector<Vec3> Card::rows(const Scene& scene, int width, int height, int first, int last) {
    if (!context_.makeCurrent(&surface_)) throw std::runtime_error("the connection to the graphics card was lost");
    renderer_->setScene(scene);
    for (const std::string& note : renderer_->takeNotes()) std::cerr << "volumetric-clouds: " << note << "\n";
    return renderer_->rows(width, height, first, last);
}

std::string Card::name() const {
    const auto text = [&](unsigned what) {
        const auto* t = reinterpret_cast<const char*>(context_.functions()->glGetString(what));
        return std::string(t ? t : "?");
    };
    return text(GL_RENDERER);
}

std::string Card::description() {
    QOpenGLFunctions* const gl = context_.functions();
    const auto text = [&](unsigned what) {
        const auto* t = reinterpret_cast<const char*>(gl->glGetString(what));
        return std::string(t ? t : "?");
    };
    const auto number = [&](unsigned what) {
        int value = 0;
        gl->glGetIntegerv(what, &value);
        return std::to_string(value);
    };
    return "OpenGL:             " + text(GL_VERSION) + "\nShader language:    " + text(GL_SHADING_LANGUAGE_VERSION) + "\nRenderer:           " + text(GL_RENDERER) +
           "\nVendor:             " + text(GL_VENDOR) + "\nLargest 2D texture: " + number(GL_MAX_TEXTURE_SIZE) + "\nLargest 3D texture: " + number(GL_MAX_3D_TEXTURE_SIZE) + "\n";
}

}  // namespace nimbus
