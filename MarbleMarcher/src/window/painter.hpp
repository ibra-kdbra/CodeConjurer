// Draws scenes and overlays with OpenGL.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/overlay.hpp"
#include "core/scene.hpp"
#include "core/tracer.hpp"
#include "window/gl.hpp"

namespace marble {

// Belongs to the OpenGL context that is current when it is made.
class Painter {
public:
    explicit Painter(const Gl& gl);
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // Calculates the scene in its own resolution.
    void drawScene(const Scene& scene, int width, int height);
    // Puts the last scene into the window, enlarged or reduced, and the overlay on it.
    void show(int windowWidth, int windowHeight, const Overlay& overlay);

    // Time the graphics card has needed for a scene a few pictures ago; negative if it is not known yet.
    double takeSceneSeconds();

    // The last scene (or the window) as a picture.
    Picture readScene();
    Picture readWindow(int width, int height);

    // The distance function of the graphics card for a list of points.
    std::vector<float> probe(const Landscape& landscape, const std::vector<vec3>& points);

private:
    struct Program {
        GLuint id = 0;
        std::vector<GLint> places;   // of the uniforms, in the order of the shared text
    };

    GLuint build(const std::string& vertex, const std::string& fragment);
    void setLandscape(const Program& program, const Landscape& landscape);
    void setScene(const Program& program, const Scene& scene);
    void findPlaces(Program& program);
    Picture read(int width, int height);

    const Gl& gl_;
    Program scene_;
    Program probe_;
    GLuint showProgram_ = 0;
    GLuint markProgram_ = 0;
    GLuint emptyArray_ = 0;
    GLuint markArray_ = 0;
    GLuint markBuffer_ = 0;
    GLuint target_ = 0;
    GLuint texture_ = 0;
    int width_ = 0;
    int height_ = 0;
    std::array<GLuint, 4> queries_{};
    std::array<bool, 4> asked_{};
    std::size_t nextQuery_ = 0;
    double sceneSeconds_ = -1;
};

}  // namespace marble
