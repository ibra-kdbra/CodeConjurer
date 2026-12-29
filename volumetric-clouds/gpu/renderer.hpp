// The renderer of the graphics card. It needs OpenGL 3.3 and calculates the same picture as core/render.hpp.
#pragma once

#include <QOpenGLFunctions_3_3_Core>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "scene.hpp"

class QOpenGLContext;

namespace nimbus {

// Why this context is not enough, or nothing.
std::string problemWith(QOpenGLContext& context);
std::string hintToProcessor();

class GpuRenderer {
public:
    // The context must be current for this and for every other call, and must share its objects with later ones. Throws
    // std::runtime_error with the complete messages of the shader compiler.
    explicit GpuRenderer(QOpenGLContext& context);
    ~GpuRenderer();
    GpuRenderer(const GpuRenderer&) = delete;
    GpuRenderer& operator=(const GpuRenderer&) = delete;

    void setScene(const Scene& scene);

    // One picture in three passes. The background always has every pixel of the picture, the clouds may have fewer.
    void drawBehind(int width, int height);
    // Rows of the clouds from above, with one pixel for `perPixel` x `perPixel` of the picture. The first call with another
    // size must begin with row 0. Returns true after the last row.
    enum class Clouds { Quick, Fine };  // two pictures of the clouds can be kept
    bool drawClouds(Clouds which, int width, int height, int perPixel, int firstRow, int rows);
    int cloudRows(int height, int perPixel) const { return (height + perPixel - 1) / perPixel; }
    void compose(Clouds which, unsigned framebuffer, int width, int height);

    // The linear light of some rows of a picture of any size, calculated in tiles.
    std::vector<Vec3> rows(int width, int height, int first, int last);

    // Milliseconds that the graphics card needed for the last complete picture of the clouds, or a negative number. It is known a
    // little later than the picture.
    double cloudTime();
    // Each measurement once, converted to the time for a picture in which the clouds have every pixel.
    double takeFullCloudTime();
    // Waits until everything that was drawn is finished.
    void finish() { gl_->glFinish(); }
    // The errors since the last call, as a text; empty if there are none.
    std::string errors();
    // Messages for the user, for example about a texture that had to be made smaller. They are given out once.
    std::vector<std::string> takeNotes() { return std::exchange(notes_, {}); }
    // A smaller limit than that of the graphics card.
    void limitTextures(int side3d, int side2d);

private:
    struct Target {
        unsigned framebuffer = 0;
        std::vector<unsigned> textures;
        int width = 0;
        int height = 0;
    };
    struct Program {
        unsigned id = 0;
        std::map<std::string, int> uniforms;
    };

    Program link(const char* name, const std::string& fragment);
    void use(const Program& program, int wholeWidth, int wholeHeight, int x, int y, int targetHeight);
    void set(const Program& program, const char* name, int value) { gl_->glUniform1i(program.uniforms.at(name), value); }
    void set(const Program& program, const char* name, float value) { gl_->glUniform1f(program.uniforms.at(name), value); }
    void resize(Target& target, int width, int height, const std::vector<unsigned>& formats);
    void drop(Target& target);
    void bind(int unit, unsigned kind, unsigned texture);
    void bindTextures();
    void behindPass(int wholeWidth, int wholeHeight, int x, int y, int width, int height);
    void cloudPass(Target& target, int wholeWidth, int wholeHeight, int x, int y, int perPixel, int firstRow, int rows);
    void composePass(const Target& clouds, unsigned framebuffer, int width, int height, int perPixel, bool develop);

    void uploadNoise(unsigned texture, std::shared_ptr<const NoiseTexture> noise, const char* name);
    void uploadField(std::shared_ptr<const HeightField> field);
    void uploadSky(const Scene& scene);
    void uploadNumbers();

    QOpenGLFunctions_3_3_Core* gl_;
    Scene scene_;
    Program behindProgram_;
    Program cloudProgram_;
    Program composeProgram_;
    unsigned vertexArray_ = 0;
    unsigned numbers_ = 0;  // uniform buffer
    unsigned shape_ = 0;
    unsigned detail_ = 0;
    unsigned field_ = 0;
    unsigned sky_ = 0;
    std::shared_ptr<const NoiseTexture> uploadedShape_;
    std::shared_ptr<const NoiseTexture> uploadedDetail_;
    std::shared_ptr<const HeightField> uploadedField_;
    std::shared_ptr<const HeightField> usedField_;  // the same or a smaller one
    std::array<double, 2> skyFor_{1e9, 1e9};
    int largest3d_ = 0;
    int largest2d_ = 0;

    Target behind_;
    struct CloudTarget {
        Target target;
        int perPixel = 1;
    };
    std::array<CloudTarget, 2> clouds_;
    Target tileBehind_;
    Target tileClouds_;
    Target tileResult_;

    unsigned query_ = 0;
    bool queryRuns_ = false;
    int queryPixels_ = 1;  // perPixel of the measured picture
    double cloudTime_ = -1;
    bool timeIsNew_ = false;
    std::vector<std::string> notes_;
};

}  // namespace nimbus
