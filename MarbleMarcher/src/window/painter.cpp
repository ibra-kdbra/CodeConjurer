#include "window/painter.hpp"

#include <algorithm>
#include <utility>

#include "embedded.hpp"

namespace marble {
namespace {

// Order of the files in CMakeLists.txt.
enum ShaderText { landscapeInputs, landscape, pictureInputs, materials, picture, mainText, probeText };

const char* const glslHead = R"(#version 330 core
#define real float
#define whole uint
#define READS
#define INPUT(type, name) uniform type name;
#define INPUT_ARRAY(type, name, count) uniform type name[count];
)";

const char* const wholePicture = R"(#version 330 core
out vec2 place;
void main() {
    vec2 corner = vec2(float((gl_VertexID & 1) << 2), float((gl_VertexID & 2) << 1)) - 1.0;
    place = corner;
    gl_Position = vec4(corner, 0.0, 1.0);
}
)";

const char* const showFragment = R"(#version 330 core
in vec2 place;
out vec4 result;
uniform sampler2D scene;

float light(vec3 colour) { return dot(colour, vec3(0.3, 0.59, 0.11)); }

// Smooths the steps of slanted edges by mixing along the edge, and sharpens everything else a little, which shows most
// if the picture has fewer points than the window.
void main() {
    vec2 at = place * 0.5 + 0.5;
    vec2 one = 1.0 / vec2(textureSize(scene, 0));
    vec3 own = texture(scene, at).rgb;
    vec3 left = texture(scene, at - vec2(one.x, 0.0)).rgb;
    vec3 right = texture(scene, at + vec2(one.x, 0.0)).rgb;
    vec3 below = texture(scene, at - vec2(0.0, one.y)).rgb;
    vec3 above = texture(scene, at + vec2(0.0, one.y)).rgb;
    float l = light(left), r = light(right), b = light(below), a = light(above), m = light(own);
    float least = min(m, min(min(l, r), min(b, a)));
    float most = max(m, max(max(l, r), max(b, a)));
    vec2 across = vec2(r - l, a - b);
    float steep = length(across);
    vec3 around = (left + right + below + above) * 0.25;
    vec3 sharp = clamp(own + (own - around) * 0.3, min(own, min(min(left, right), min(below, above))),
                       max(own, max(max(left, right), max(below, above))));
    float edge = steep > 1e-4 ? smoothstep(0.06, 0.16, most - least) : 0.0;
    if (edge > 0.0) {
        vec2 along = vec2(-across.y, across.x) / steep * one;
        vec3 mixed = 0.3 * (texture(scene, at + along * 0.6).rgb + texture(scene, at - along * 0.6).rgb) +
                     0.2 * (texture(scene, at + along * 1.7).rgb + texture(scene, at - along * 1.7).rgb);
        sharp = mix(sharp, mixed, edge * 0.85);
    }
    result = vec4(sharp, 1.0);
}
)";

const char* const markVertex = R"(#version 330 core
layout(location = 0) in vec4 ends;
layout(location = 1) in vec2 form;    // radius, kind
layout(location = 2) in vec4 colour;
uniform vec2 window;
flat out vec4 markEnds;
flat out vec2 markForm;
flat out vec4 markColour;
out vec2 at;
void main() {
    float around = (form.y < 0.5 ? form.x : 0.0) + 1.0;
    vec2 low = min(ends.xy, ends.zw) - around;
    vec2 high = max(ends.xy, ends.zw) + around;
    at = mix(low, high, vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)));
    markEnds = ends;
    markForm = form;
    markColour = colour;
    gl_Position = vec4(at.x / window.x * 2.0 - 1.0, 1.0 - at.y / window.y * 2.0, 0.0, 1.0);
}
)";

const char* const markFragment = R"(#version 330 core
flat in vec4 markEnds;
flat in vec2 markForm;
flat in vec4 markColour;
in vec2 at;
out vec4 result;
void main() {
    float away;
    if (markForm.y < 0.5) {
        vec2 way = markEnds.zw - markEnds.xy;
        float part = clamp(dot(at - markEnds.xy, way) / max(dot(way, way), 1e-6), 0.0, 1.0);
        away = length(at - markEnds.xy - way * part) - markForm.x;
    } else {
        vec2 middle = (markEnds.xy + markEnds.zw) * 0.5;
        vec2 beyond = abs(at - middle) - (markEnds.zw - markEnds.xy) * 0.5 + markForm.x;
        away = length(max(beyond, 0.0)) + min(max(beyond.x, beyond.y), 0.0) - markForm.x;
    }
    result = vec4(markColour.rgb, markColour.a * clamp(0.5 - away, 0.0, 1.0));
}
)";

std::string sharedText(std::initializer_list<ShaderText> parts) {
    std::string text = glslHead;
    for (const ShaderText part : parts) {
        text += shaderTexts[part];
    }
    return text;
}

void setUniform(const Gl& gl, GLint place, int value) { gl.Uniform1i(place, value); }
void setUniform(const Gl& gl, GLint place, real value) { gl.Uniform1f(place, static_cast<float>(value)); }
void setUniform(const Gl& gl, GLint place, const vec3& v) {
    gl.Uniform3f(place, static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z));
}
void setUniform(const Gl& gl, GLint place, const vec4& v) {
    gl.Uniform4f(place, static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), static_cast<float>(v.w));
}

}  // namespace

Painter::Painter(const Gl& gl) : gl_(gl) {
    scene_.id = build(wholePicture, sharedText({landscapeInputs, landscape, pictureInputs, materials, picture, mainText}));
    findPlaces(scene_);
    probe_.id = build(wholePicture, sharedText({landscapeInputs, landscape, probeText}));
    findPlaces(probe_);
    showProgram_ = build(wholePicture, showFragment);
    markProgram_ = build(markVertex, markFragment);

    gl_.GenVertexArrays(1, &emptyArray_);
    gl_.GenVertexArrays(1, &markArray_);
    gl_.GenBuffers(1, &markBuffer_);
    gl_.BindVertexArray(markArray_);
    gl_.BindBuffer(GL_ARRAY_BUFFER, markBuffer_);
    const GLsizei stride = 10 * sizeof(float);
    const std::array<std::pair<int, int>, 3> parts{{{4, 0}, {2, 4}, {4, 6}}};
    for (GLuint i = 0; i < parts.size(); ++i) {
        gl_.EnableVertexAttribArray(i);
        gl_.VertexAttribPointer(i, parts[i].first, GL_FLOAT, GL_FALSE, stride,
                                reinterpret_cast<const void*>(static_cast<std::size_t>(parts[i].second) * sizeof(float)));
        gl_.VertexAttribDivisor(i, 1);
    }
    gl_.GenFramebuffers(1, &target_);
    gl_.GenTextures(1, &texture_);
    gl_.GenQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
}

Painter::~Painter() {
    for (const GLuint program : {scene_.id, probe_.id, showProgram_, markProgram_}) gl_.DeleteProgram(program);
    gl_.DeleteVertexArrays(1, &emptyArray_);
    gl_.DeleteVertexArrays(1, &markArray_);
    gl_.DeleteBuffers(1, &markBuffer_);
    gl_.DeleteFramebuffers(1, &target_);
    gl_.DeleteTextures(1, &texture_);
    gl_.DeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
}

GLuint Painter::build(const std::string& vertex, const std::string& fragment) {
    const GLuint program = gl_.CreateProgram();
    std::array<GLuint, 2> shaders{};
    const std::array<std::pair<GLenum, const std::string*>, 2> texts{{{GL_VERTEX_SHADER, &vertex}, {GL_FRAGMENT_SHADER, &fragment}}};
    std::string problem;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        shaders[i] = gl_.CreateShader(texts[i].first);
        const char* text = texts[i].second->c_str();
        gl_.ShaderSource(shaders[i], 1, &text, nullptr);
        gl_.CompileShader(shaders[i]);
        GLint good = GL_FALSE;
        gl_.GetShaderiv(shaders[i], GL_COMPILE_STATUS, &good);
        if (good != GL_TRUE) {
            char log[2048] = "";
            gl_.GetShaderInfoLog(shaders[i], sizeof log, nullptr, log);
            problem = log;
        }
        gl_.AttachShader(program, shaders[i]);
    }
    if (problem.empty()) {
        gl_.LinkProgram(program);
        GLint good = GL_FALSE;
        gl_.GetProgramiv(program, GL_LINK_STATUS, &good);
        if (good != GL_TRUE) {
            char log[2048] = "";
            gl_.GetProgramInfoLog(program, sizeof log, nullptr, log);
            problem = log;
        }
    }
    for (const GLuint shader : shaders) gl_.DeleteShader(shader);
    if (!problem.empty()) {
        gl_.DeleteProgram(program);
        throw WindowError("the graphics driver does not accept a shader: " + problem);
    }
    return program;
}

// The uniforms are found and set by walking through the lists that also declare them.
void Painter::findPlaces(Program& program) {
#define INPUT(type, name) program.places.push_back(gl_.GetUniformLocation(program.id, #name));
#define INPUT_ARRAY(type, name, count) \
    for (int i = 0; i < count; ++i)    \
        program.places.push_back(gl_.GetUniformLocation(program.id, (#name "[" + std::to_string(i) + "]").c_str()));
#include "shared/landscape_inputs.glsl"
#include "shared/picture_inputs.glsl"
#undef INPUT_ARRAY
#undef INPUT
}

void Painter::setLandscape(const Program& program, const Landscape& landscape) {
    gl_.UseProgram(program.id);
    const GLint* place = program.places.data();
#define INPUT(type, name) setUniform(gl_, *place++, landscape.name);
#define INPUT_ARRAY(type, name, count) for (int i = 0; i < count; ++i) setUniform(gl_, *place++, landscape.name[i]);
#include "shared/landscape_inputs.glsl"
#undef INPUT_ARRAY
#undef INPUT
}

void Painter::setScene(const Program& program, const Scene& scene) {
    setLandscape(program, scene);
    std::size_t before = 0;
#define INPUT(type, name) ++before;
#define INPUT_ARRAY(type, name, count) before += count;
#include "shared/landscape_inputs.glsl"
#undef INPUT_ARRAY
#undef INPUT
    const GLint* place = program.places.data() + before;
#define INPUT(type, name) setUniform(gl_, *place++, scene.name);
#include "shared/picture_inputs.glsl"
#undef INPUT
}

void Painter::drawScene(const Scene& scene, int width, int height) {
    gl_.BindFramebuffer(GL_FRAMEBUFFER, target_);
    if (width != width_ || height != height_) {
        gl_.BindTexture(GL_TEXTURE_2D, texture_);
        gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_, 0);
        if (gl_.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            throw WindowError("the graphics card cannot draw into a picture of " + std::to_string(width) + "x" + std::to_string(height));
        }
        width_ = width;
        height_ = height;
    }
    gl_.Viewport(0, 0, width, height);
    gl_.Disable(GL_BLEND);
    setScene(scene_, scene);
    gl_.BindVertexArray(emptyArray_);

    if (asked_[nextQuery_]) {
        GLint ready = 0;
        gl_.GetQueryObjectiv(queries_[nextQuery_], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready != 0) {
            GLuint64 nanoseconds = 0;
            gl_.GetQueryObjectui64v(queries_[nextQuery_], GL_QUERY_RESULT, &nanoseconds);
            sceneSeconds_ = static_cast<double>(nanoseconds) * 1e-9;
            asked_[nextQuery_] = false;
        }
    }
    const bool measure = !asked_[nextQuery_];
    if (measure) gl_.BeginQuery(GL_TIME_ELAPSED, queries_[nextQuery_]);
    gl_.DrawArrays(GL_TRIANGLES, 0, 3);
    if (measure) {
        gl_.EndQuery(GL_TIME_ELAPSED);
        asked_[nextQuery_] = true;
    }
    nextQuery_ = (nextQuery_ + 1) % queries_.size();
}

double Painter::takeSceneSeconds() { return std::exchange(sceneSeconds_, -1); }

void Painter::show(int windowWidth, int windowHeight, const Overlay& overlay) {
    gl_.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl_.Viewport(0, 0, windowWidth, windowHeight);
    gl_.Disable(GL_BLEND);
    gl_.UseProgram(showProgram_);
    gl_.ActiveTexture(GL_TEXTURE0);
    gl_.BindTexture(GL_TEXTURE_2D, texture_);
    gl_.BindVertexArray(emptyArray_);
    gl_.DrawArrays(GL_TRIANGLES, 0, 3);

    if (overlay.marks().empty()) {
        return;
    }
    std::vector<float> data;
    data.reserve(overlay.marks().size() * 10);
    for (const Mark& mark : overlay.marks()) {
        for (const double v : {mark.ax, mark.ay, mark.bx, mark.by, mark.radius}) data.push_back(static_cast<float>(v));
        data.push_back(mark.kind == Mark::Kind::stroke ? 0.0f : 1.0f);
        data.insert(data.end(), {mark.colour.r, mark.colour.g, mark.colour.b, mark.colour.a});
    }
    gl_.Enable(GL_BLEND);
    gl_.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl_.UseProgram(markProgram_);
    gl_.Uniform2f(gl_.GetUniformLocation(markProgram_, "window"), static_cast<float>(windowWidth), static_cast<float>(windowHeight));
    gl_.BindVertexArray(markArray_);
    gl_.BindBuffer(GL_ARRAY_BUFFER, markBuffer_);
    gl_.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)), data.data(), GL_STREAM_DRAW);
    gl_.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(overlay.marks().size()));
}

Picture Painter::read(int width, int height) {
    Picture picture;
    picture.width = width;
    picture.height = height;
    const std::size_t row = static_cast<std::size_t>(width) * 3;
    std::vector<std::uint8_t> upsideDown(row * static_cast<std::size_t>(height));
    gl_.PixelStorei(GL_PACK_ALIGNMENT, 1);
    gl_.ReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, upsideDown.data());
    for (int y = height - 1; y >= 0; --y) {
        const auto from = upsideDown.begin() + static_cast<std::ptrdiff_t>(row * static_cast<std::size_t>(y));
        picture.rgb.insert(picture.rgb.end(), from, from + static_cast<std::ptrdiff_t>(row));
    }
    return picture;
}

Picture Painter::readScene() {
    gl_.BindFramebuffer(GL_FRAMEBUFFER, target_);
    return read(width_, height_);
}

Picture Painter::readWindow(int width, int height) {
    gl_.BindFramebuffer(GL_FRAMEBUFFER, 0);
    return read(width, height);
}

std::vector<float> Painter::probe(const Landscape& landscape, const std::vector<vec3>& points) {
    const int width = 256;
    const int height = static_cast<int>((points.size() + 255) / 256);
    std::vector<float> data(static_cast<std::size_t>(width * height) * 4);
    for (std::size_t i = 0; i < points.size(); ++i) {
        data[i * 4] = static_cast<float>(points[i].x);
        data[i * 4 + 1] = static_cast<float>(points[i].y);
        data[i * 4 + 2] = static_cast<float>(points[i].z);
    }
    std::array<GLuint, 2> textures{};
    GLuint target = 0;
    gl_.GenTextures(2, textures.data());
    gl_.GenFramebuffers(1, &target);
    gl_.ActiveTexture(GL_TEXTURE0);
    for (std::size_t i = 0; i < 2; ++i) {  // the second one stays bound: no feedback, as `points` is bound again below
        gl_.BindTexture(GL_TEXTURE_2D, textures[i]);
        gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA, GL_FLOAT, i == 0 ? data.data() : nullptr);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    gl_.BindFramebuffer(GL_FRAMEBUFFER, target);
    gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
    if (gl_.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        throw WindowError("the graphics card cannot write single precision numbers");
    }
    gl_.Viewport(0, 0, width, height);
    gl_.Disable(GL_BLEND);
    setLandscape(probe_, landscape);
    gl_.Uniform1i(gl_.GetUniformLocation(probe_.id, "points"), 0);
    gl_.BindTexture(GL_TEXTURE_2D, textures[0]);
    gl_.BindVertexArray(emptyArray_);
    gl_.DrawArrays(GL_TRIANGLES, 0, 3);
    gl_.ReadPixels(0, 0, width, height, GL_RGBA, GL_FLOAT, data.data());
    gl_.DeleteFramebuffers(1, &target);
    gl_.DeleteTextures(2, textures.data());

    std::vector<float> distances(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) distances[i] = data[i * 4];
    return distances;
}

}  // namespace marble
