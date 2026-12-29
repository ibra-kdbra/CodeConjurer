// Puts a picture on the screen or into a file.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "chess3d/play/picture.hpp"
#include "chess3d/scene/shapes.hpp"
#include "gl.hpp"

namespace window {

enum class Quality { Low, Normal, High };

/// How finely the pieces are divided for a quality.
constexpr scene::Detail detailOf(Quality quality) {
    return quality == Quality::Low ? scene::Detail::Low : quality == Quality::Normal ? scene::Detail::Normal : scene::Detail::High;
}

/// Needs a current OpenGL 3.3 context for its whole life.
class Renderer {
public:
    explicit Renderer(Quality quality) : quality_(quality) {}
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Prepares shaders and shapes. On failure `error` is one readable line and `details` the complete message of the driver.
    bool prepare(std::string& error, std::string& details);

    /// Makes one program for the graphics card, only after prepare(). The result is 0 if a part of it is wrong.
    unsigned build(const char* name, const std::string& vertex, const std::string& fragment, std::string& error, std::string& details);

    /// Draws into the window. The size is the one of the whole picture in pixels.
    void draw(const play::Picture& picture, const scene::View& view, int width, int height);

    /// Draws a picture of any size that the program accepts, in bands from the top to the bottom. `band` gets the rows of each one, 3 bytes for
    /// each pixel. The graphics card never has to hold more than a small part.
    bool drawToMemory(const play::Picture& picture, const scene::View& view, int width, int height,
                      const std::function<void(const std::uint8_t* rows, int count)>& band, std::string& error);

    /// The first OpenGL error since the last call, 0 for none.
    unsigned takeGlError();

private:
    struct Body {
        unsigned array = 0;
        unsigned vertices = 0;
        unsigned indices = 0;
        int count = 0;
    };

    /// The part of the whole picture that is drawn, in pixels from the lower left corner.
    struct Tile {
        int x;
        int y;
        int width;
        int height;
    };

    Body upload(const scene::Mesh& mesh);
    void drawShadows(const play::Picture& picture);
    void drawTile(const play::Picture& picture, const scene::View& view, int width, int height, const Tile& tile);
    void drawBody(const Body& body);
    void drawShapes(const std::vector<play::Shape>& shapes, const float matrix[16], const std::array<float, 4>& tile, float margin);
    int place(unsigned program, const char* name) const { return gl_.GetUniformLocation(program, name); }

    Quality quality_;
    Gl gl_;
    unsigned solidProgram_ = 0;
    unsigned shapeProgram_ = 0;
    unsigned backgroundProgram_ = 0;
    unsigned shadowProgram_ = 0;
    std::array<Body, 6> pieces_;
    Body board_;
    unsigned shapeArray_ = 0;
    unsigned shapeBuffer_ = 0;
    unsigned emptyArray_ = 0;
    unsigned shadowMap_ = 0;
    unsigned shadowTarget_ = 0;
    std::array<float, 16> lightMatrix_{};
};

}  // namespace window
