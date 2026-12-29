#include "renderer.hpp"

#include <QOpenGLContext>
#include <QOpenGLVersionFunctionsFactory>
#include <stdexcept>

#include "shaders.hpp"
#include "sky.hpp"

namespace nimbus {
namespace {

constexpr int tileSide = 512;
constexpr int skyWidth = 64;
constexpr int skyHeight = 128;

enum Unit { ShapeUnit, DetailUnit, HeightUnit, SkyUnit, BehindUnit, CloudUnit, SolidUnit };

std::string versionOf(const QOpenGLContext& context) {
    const QSurfaceFormat format = context.format();
    return std::to_string(format.majorVersion()) + "." + std::to_string(format.minorVersion());
}

}  // namespace

std::string hintToProcessor() { return "A picture without the graphics card is possible: volumetric-clouds --render clouds.ppm --renderer cpu"; }

std::string problemWith(QOpenGLContext& context) {
    if (context.isOpenGLES()) return "the graphics driver only offers OpenGL ES " + versionOf(context) + ", but OpenGL 3.3 is needed";
    if (context.format().version() < std::pair(3, 3)) return "the graphics driver offers OpenGL " + versionOf(context) + ", but at least 3.3 is needed";
    if (!QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_3_3_Core>(&context)) return "the functions of OpenGL 3.3 are missing, the driver offers " + versionOf(context);
    return "";
}

GpuRenderer::GpuRenderer(QOpenGLContext& context) : gl_(QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_3_3_Core>(&context)) {
    if (!gl_ || !gl_->initializeOpenGLFunctions()) throw std::runtime_error(problemWith(context));
    while (gl_->glGetError() != GL_NO_ERROR) {  // errors of others are none of ours
    }
    gl_->glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &largest3d_);
    gl_->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest2d_);

    const std::string head = std::string("#version 330 core\n") + "#define STAR_SHARE " + std::to_string(starShare) + "\n#define DARKEST " + std::to_string(darkest) + "\n#define LOOKS_PER_STEP " + std::to_string(looksPerStep) +
                             "\n#define FARTHEST_GROUND " + std::to_string(farthestGround) + "\n#define AIRGLOW " + std::to_string(airglow) + "\n";
    behindProgram_ = link("behind", head + shaders::scene + shaders::clouds + shaders::behind);
    cloudProgram_ = link("clouds", head + shaders::scene + shaders::clouds + shaders::cloudPass);
    composeProgram_ = link("compose", head + shaders::scene + shaders::compose);

    gl_->glGenVertexArrays(1, &vertexArray_);
    gl_->glGenBuffers(1, &numbers_);
    gl_->glGenQueries(1, &query_);
    for (unsigned* texture : {&shape_, &detail_, &field_, &sky_}) gl_->glGenTextures(1, texture);
    const std::string problem = errors();
    if (!problem.empty()) throw std::runtime_error("OpenGL reports " + problem + " at the start");
}

GpuRenderer::~GpuRenderer() {
    for (Target* target : {&behind_, &clouds_[0].target, &clouds_[1].target, &tileBehind_, &tileClouds_, &tileResult_}) drop(*target);
    for (const unsigned texture : {shape_, detail_, field_, sky_}) gl_->glDeleteTextures(1, &texture);
    for (const Program* program : {&behindProgram_, &cloudProgram_, &composeProgram_}) gl_->glDeleteProgram(program->id);
    gl_->glDeleteQueries(1, &query_);
    gl_->glDeleteBuffers(1, &numbers_);
    gl_->glDeleteVertexArrays(1, &vertexArray_);
}

GpuRenderer::Program GpuRenderer::link(const char* name, const std::string& fragment) {
    const std::string vertex = std::string("#version 330 core\n") + shaders::full;
    std::string problems;
    const auto compile = [&](unsigned kind, const std::string& source) {
        const unsigned shader = gl_->glCreateShader(kind);
        const char* text = source.c_str();
        gl_->glShaderSource(shader, 1, &text, nullptr);
        gl_->glCompileShader(shader);
        int good = 0;
        int length = 0;
        gl_->glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
        gl_->glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(1, length)), '\0');
        gl_->glGetShaderInfoLog(shader, static_cast<int>(log.size()), nullptr, log.data());
        if (!good) problems += log.c_str();
        return shader;
    };
    Program program;
    const unsigned shaders[2] = {compile(GL_VERTEX_SHADER, vertex), compile(GL_FRAGMENT_SHADER, fragment)};
    program.id = gl_->glCreateProgram();
    for (const unsigned shader : shaders) gl_->glAttachShader(program.id, shader);
    if (problems.empty()) {
        gl_->glLinkProgram(program.id);
        int good = 0;
        int length = 0;
        gl_->glGetProgramiv(program.id, GL_LINK_STATUS, &good);
        gl_->glGetProgramiv(program.id, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(1, length)), '\0');
        gl_->glGetProgramInfoLog(program.id, static_cast<int>(log.size()), nullptr, log.data());
        if (!good) problems = std::string(log.c_str()) + "\n";
    }
    for (const unsigned shader : shaders) gl_->glDeleteShader(shader);
    if (!problems.empty()) {
        gl_->glDeleteProgram(program.id);
        throw std::runtime_error(std::string("the shader '") + name + "' cannot be used:\n" + problems);
    }
    for (const char* uniform : {"wholeSize", "origin", "targetHeight", "perPixel", "develop"}) program.uniforms[uniform] = gl_->glGetUniformLocation(program.id, uniform);
    gl_->glUseProgram(program.id);
    for (const auto& [sampler, unit] : {std::pair{"shapeTexture", ShapeUnit}, {"detailTexture", DetailUnit}, {"heights", HeightUnit}, {"skyTable", SkyUnit}, {"behindTexture", BehindUnit},
                                        {"cloudTexture", CloudUnit}, {"solidTexture", SolidUnit}})
        gl_->glUniform1i(gl_->glGetUniformLocation(program.id, sampler), unit);
    gl_->glUniformBlockBinding(program.id, gl_->glGetUniformBlockIndex(program.id, "Scene"), 0);
    return program;
}

std::string GpuRenderer::errors() {
    std::string text;
    for (int i = 0; i < 20; ++i) {
        const unsigned error = gl_->glGetError();
        if (error == GL_NO_ERROR) break;
        const char* name = error == GL_INVALID_ENUM                    ? "GL_INVALID_ENUM"
                           : error == GL_INVALID_VALUE                 ? "GL_INVALID_VALUE"
                           : error == GL_INVALID_OPERATION             ? "GL_INVALID_OPERATION"
                           : error == GL_INVALID_FRAMEBUFFER_OPERATION ? "GL_INVALID_FRAMEBUFFER_OPERATION"
                           : error == GL_OUT_OF_MEMORY                 ? "GL_OUT_OF_MEMORY"
                                                                       : "an unknown error";
        text += (text.empty() ? "" : ", ") + std::string(name);
    }
    return text;
}

void GpuRenderer::limitTextures(int side3d, int side2d) {
    largest3d_ = std::min(largest3d_, side3d);
    largest2d_ = std::min(largest2d_, side2d);
}

void GpuRenderer::bind(int unit, unsigned kind, unsigned texture) {
    gl_->glActiveTexture(GL_TEXTURE0 + static_cast<unsigned>(unit));
    gl_->glBindTexture(kind, texture);
}

// --- What the shaders read ---

void GpuRenderer::uploadNoise(unsigned texture, std::shared_ptr<const NoiseTexture> noise, const char* name) {
    const int wanted = noise->size();
    bind(ShapeUnit, GL_TEXTURE_3D, texture);
    errors();
    while (true) {
        const int size = noise->size();
        if (size <= largest3d_) {
            gl_->glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16, size, size, size, 0, GL_RGBA, GL_UNSIGNED_SHORT, noise->texels().data());
            if (errors().empty()) break;
        }
        if (size <= 16) throw std::runtime_error(std::string("the graphics card has no room for the ") + name + " texture");
        noise = std::make_shared<const NoiseTexture>(noise->halved());
    }
    gl_->glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (const unsigned axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) gl_->glTexParameteri(GL_TEXTURE_3D, axis, GL_REPEAT);
    if (noise->size() != wanted)
        notes_.push_back(std::string("The graphics card has no room for the ") + name + " texture with " + std::to_string(wanted) + " points per axis, it has " + std::to_string(noise->size()) + " now");
}

void GpuRenderer::uploadField(std::shared_ptr<const HeightField> field) {
    const HeightField& wanted = *field;
    usedField_ = field;
    bind(HeightUnit, GL_TEXTURE_2D, field_);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    errors();
    while (true) {
        if (std::max(usedField_->width(), usedField_->depth()) <= largest2d_) {
            gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, usedField_->width(), usedField_->depth(), 0, GL_RED, GL_FLOAT, usedField_->heights().data());
            if (errors().empty()) break;
        }
        if (usedField_->width() < 16 && usedField_->depth() < 16) throw std::runtime_error("the graphics card has no room for the terrain");
        usedField_ = std::make_shared<const HeightField>(usedField_->halved());
    }
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    if (usedField_->width() != wanted.width())
        notes_.push_back("The graphics card has no room for the whole terrain, it has " + std::to_string(usedField_->width()) + " x " + std::to_string(usedField_->depth()) + " points now");
}

// The upper half of the sky, for a white sun of strength 1; the shader does not have to go through the atmosphere.
void GpuRenderer::uploadSky(const Scene& scene) {
    const double sunElevation = std::asin(std::clamp(scene.toSun.y, -1.0, 1.0)) * 180 / pi;
    std::vector<float> table;
    table.reserve(skyWidth * skyHeight * 3);
    for (int y = 0; y < skyHeight; ++y) {
        const double root = static_cast<double>(y) / (skyHeight - 1);
        for (int x = 0; x < skyWidth; ++x) {
            const Vec3 direction = directionOf(root * root * 90, 180.0 * x / (skyWidth - 1));
            const Vec3 light = atmosphere().radiance(scene.altitude, direction, directionOf(sunElevation, 0));
            for (int axis = 0; axis < 3; ++axis) table.push_back(static_cast<float>(light[axis]));
        }
    }
    bind(SkyUnit, GL_TEXTURE_2D, sky_);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32F, skyWidth, skyHeight, 0, GL_RGB, GL_FLOAT, table.data());
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// The order is that of the block in shaders/scene.glsl.
void GpuRenderer::uploadNumbers() {
    const Scene& s = scene_;
    const Ground ground(usedField_, s.ground->level(), s.ground->height(), s.ground->cell() * std::max(s.ground->field().width(), s.ground->field().depth()));
    std::vector<float> numbers;
    const auto put = [&](double x, double y, double z, double w) {
        for (const double v : {x, y, z, w}) numbers.push_back(static_cast<float>(v));
    };
    const auto vec = [&](const Vec3& v, double w) { put(v.x, v.y, v.z, w); };
    const auto pattern = [&](const Pattern& p) {
        vec(p.shift, p.scale);
        put(p.weights[0], p.weights[1], p.weights[2], p.weights[3]);
        put(p.low, p.high, p.isUsed() ? 1 : 0, 0);
    };
    vec(s.eye, s.slope);
    vec(s.right, s.sunRadius);
    vec(s.up, s.starStrength);
    vec(s.forward, s.visibility);
    vec(s.toSun, s.exposure);
    vec(s.sunLight, 1 / s.gamma);
    vec(s.skyLight, discRadiance / sunIrradiance);
    vec(s.sunColour, s.light.absorption);
    vec(s.light.sky, s.light.albedo);
    vec(s.volume.low, s.light.minimum);
    vec(s.volume.high, s.light.scattering);
    put(s.forwardLobe, s.backwardLobe, s.backwardShare, s.thickness);
    put(s.threshold, s.roundness, s.erosion, s.softness);
    pattern(s.shape);
    pattern(s.detail);
    put(ground.level(), ground.height(), ground.cell(), ground.steepest());
    const int whole[8] = {ground.field().width(), ground.field().depth(), ground.field().edge() == HeightField::Edge::Mirror ? 1 : 0, static_cast<int>(s.seed),
                          s.steps,                s.light.steps,          Ground::mostSteps,                                          0};
    const std::size_t floats = numbers.size() * sizeof(float);
    gl_->glBindBuffer(GL_UNIFORM_BUFFER, numbers_);
    gl_->glBufferData(GL_UNIFORM_BUFFER, static_cast<GLsizeiptr>(floats + sizeof whole), nullptr, GL_DYNAMIC_DRAW);
    gl_->glBufferSubData(GL_UNIFORM_BUFFER, 0, static_cast<GLsizeiptr>(floats), numbers.data());
    gl_->glBufferSubData(GL_UNIFORM_BUFFER, static_cast<GLintptr>(floats), sizeof whole, whole);
    gl_->glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

void GpuRenderer::setScene(const Scene& scene) {
    if (scene.shapeTexture != uploadedShape_) uploadNoise(shape_, uploadedShape_ = scene.shapeTexture, "shape");
    if (scene.detailTexture != uploadedDetail_) uploadNoise(detail_, uploadedDetail_ = scene.detailTexture, "detail");
    const std::shared_ptr<const HeightField> field = scene.ground->sharedField();
    if (field != uploadedField_) uploadField(uploadedField_ = field);
    if (skyFor_ != std::array{scene.altitude, scene.toSun.y}) {
        uploadSky(scene);
        skyFor_ = {scene.altitude, scene.toSun.y};
    }
    scene_ = scene;
    uploadNumbers();
}

// --- Targets ---

void GpuRenderer::drop(Target& target) {
    if (target.framebuffer) gl_->glDeleteFramebuffers(1, &target.framebuffer);
    if (!target.textures.empty()) gl_->glDeleteTextures(static_cast<int>(target.textures.size()), target.textures.data());
    target = {};
}

void GpuRenderer::resize(Target& target, int width, int height, const std::vector<unsigned>& formats) {
    if (target.width == width && target.height == height) return;
    drop(target);
    target.width = width;
    target.height = height;
    target.textures.resize(formats.size());
    gl_->glGenFramebuffers(1, &target.framebuffer);
    gl_->glGenTextures(static_cast<int>(formats.size()), target.textures.data());
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
    std::vector<unsigned> buffers;
    for (std::size_t i = 0; i < formats.size(); ++i) {
        bind(BehindUnit, GL_TEXTURE_2D, target.textures[i]);
        gl_->glTexImage2D(GL_TEXTURE_2D, 0, static_cast<int>(formats[i]), width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        buffers.push_back(GL_COLOR_ATTACHMENT0 + static_cast<unsigned>(i));
        gl_->glFramebufferTexture2D(GL_FRAMEBUFFER, buffers.back(), GL_TEXTURE_2D, target.textures[i], 0);
    }
    gl_->glDrawBuffers(static_cast<int>(buffers.size()), buffers.data());
    if (gl_->glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("the graphics card has no room for a picture with " + std::to_string(width) + " x " + std::to_string(height) + " pixels");
}

// --- Passes ---

void GpuRenderer::use(const Program& program, int wholeWidth, int wholeHeight, int x, int y, int targetHeight) {
    gl_->glUseProgram(program.id);
    gl_->glUniform2i(program.uniforms.at("wholeSize"), wholeWidth, wholeHeight);
    gl_->glUniform2i(program.uniforms.at("origin"), x, y);
    set(program, "targetHeight", targetHeight);
    gl_->glBindBufferBase(GL_UNIFORM_BUFFER, 0, numbers_);
    gl_->glBindVertexArray(vertexArray_);
    // Whoever has drawn before may have left something switched on.
    for (const unsigned what : {GL_DEPTH_TEST, GL_STENCIL_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_FRAMEBUFFER_SRGB}) gl_->glDisable(what);
    gl_->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void GpuRenderer::bindTextures() {
    // Something is bound to every sampler of a program, also to those that a pass does not use.
    for (const int unit : {ShapeUnit, DetailUnit}) bind(unit, GL_TEXTURE_3D, unit == ShapeUnit ? shape_ : detail_);
    bind(HeightUnit, GL_TEXTURE_2D, field_);
    bind(SkyUnit, GL_TEXTURE_2D, sky_);
}

void GpuRenderer::behindPass(int wholeWidth, int wholeHeight, int x, int y, int width, int height) {
    use(behindProgram_, wholeWidth, wholeHeight, x, y, height);
    bindTextures();
    gl_->glViewport(0, 0, width, height);
    gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GpuRenderer::cloudPass(Target& target, int wholeWidth, int wholeHeight, int x, int y, int perPixel, int firstRow, int rows) {
    use(cloudProgram_, wholeWidth, wholeHeight, x, y, target.height);
    set(cloudProgram_, "perPixel", static_cast<float>(perPixel));
    bindTextures();
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
    gl_->glViewport(0, 0, target.width, target.height);
    gl_->glEnable(GL_SCISSOR_TEST);
    gl_->glScissor(0, target.height - firstRow - rows, target.width, rows);
    gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
    gl_->glDisable(GL_SCISSOR_TEST);
}

void GpuRenderer::composePass(const Target& clouds, unsigned framebuffer, int width, int height, int perPixel, bool develop) {
    use(composeProgram_, width, height, 0, 0, height);
    set(composeProgram_, "perPixel", static_cast<float>(perPixel));
    set(composeProgram_, "develop", develop ? 1 : 0);
    bind(CloudUnit, GL_TEXTURE_2D, clouds.textures[0]);
    bind(SolidUnit, GL_TEXTURE_2D, clouds.textures[1]);
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    gl_->glViewport(0, 0, width, height);
    gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GpuRenderer::drawBehind(int width, int height) {
    resize(behind_, width, height, {GL_RGBA32F});
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, behind_.framebuffer);
    behindPass(width, height, 0, 0, width, height);
}

bool GpuRenderer::drawClouds(Clouds which, int width, int height, int perPixel, int firstRow, int rows) {
    CloudTarget& clouds = clouds_[static_cast<std::size_t>(which)];
    const int count = cloudRows(height, perPixel);
    resize(clouds.target, (width + perPixel - 1) / perPixel, count, {GL_RGBA32F, GL_R32F});
    clouds.perPixel = perPixel;
    bind(BehindUnit, GL_TEXTURE_2D, behind_.textures[0]);
    rows = std::min(rows, count - firstRow);
    const bool isWhole = firstRow == 0 && rows == count;
    if (isWhole && !queryRuns_) gl_->glBeginQuery(GL_TIME_ELAPSED, query_);
    cloudPass(clouds.target, width, height, 0, 0, perPixel, firstRow, rows);
    if (isWhole && !queryRuns_) {
        gl_->glEndQuery(GL_TIME_ELAPSED);
        queryRuns_ = true;
        queryPixels_ = perPixel;
    }
    return firstRow + rows == count;
}

double GpuRenderer::cloudTime() {
    if (queryRuns_) {
        int ready = 0;
        gl_->glGetQueryObjectiv(query_, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready) {
            GLuint64 nanoseconds = 0;
            gl_->glGetQueryObjectui64v(query_, GL_QUERY_RESULT, &nanoseconds);
            cloudTime_ = static_cast<double>(nanoseconds) * 1e-6;
            queryRuns_ = false;
            timeIsNew_ = true;
        }
    }
    return cloudTime_;
}

double GpuRenderer::takeFullCloudTime() {
    const double time = cloudTime();
    return std::exchange(timeIsNew_, false) ? time * queryPixels_ * queryPixels_ : -1;
}

void GpuRenderer::compose(Clouds which, unsigned framebuffer, int width, int height) {
    const CloudTarget& clouds = clouds_[static_cast<std::size_t>(which)];
    bind(BehindUnit, GL_TEXTURE_2D, behind_.textures[0]);
    composePass(clouds.target, framebuffer, width, height, clouds.perPixel, true);
}

std::vector<Vec3> GpuRenderer::rows(int width, int height, int first, int last) {
    std::vector<Vec3> light(static_cast<std::size_t>(width) * static_cast<std::size_t>(last - first));
    const int tileHeight = std::min(tileSide, last - first);
    for (int y = first; y < last; y += tileHeight) {
        for (int x = 0; x < width; x += tileSide) {
            const int columns = std::min(tileSide, width - x);
            const int count = std::min(tileHeight, last - y);
            resize(tileBehind_, columns, count, {GL_RGBA32F});
            resize(tileClouds_, columns, count, {GL_RGBA32F, GL_R32F});
            resize(tileResult_, columns, count, {GL_RGBA32F});
            gl_->glBindFramebuffer(GL_FRAMEBUFFER, tileBehind_.framebuffer);
            behindPass(width, height, x, y, columns, count);
            bind(BehindUnit, GL_TEXTURE_2D, tileBehind_.textures[0]);
            cloudPass(tileClouds_, width, height, x, y, 1, 0, count);
            composePass(tileClouds_, tileResult_.framebuffer, columns, count, 1, false);
            std::vector<float> read(static_cast<std::size_t>(columns) * static_cast<std::size_t>(count) * 4);
            gl_->glPixelStorei(GL_PACK_ALIGNMENT, 4);
            gl_->glReadPixels(0, 0, columns, count, GL_RGBA, GL_FLOAT, read.data());
            for (int row = 0; row < count; ++row)
                for (int column = 0; column < columns; ++column) {
                    const float* pixel = &read[(static_cast<std::size_t>(count - 1 - row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column)) * 4];
                    light[static_cast<std::size_t>(y + row - first) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x + column)] = {pixel[0], pixel[1], pixel[2]};
                }
        }
    }
    const std::string problem = errors();
    if (!problem.empty()) throw std::runtime_error("OpenGL reports " + problem + " while drawing");
    return light;
}

}  // namespace nimbus
