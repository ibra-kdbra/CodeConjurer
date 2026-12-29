#include "renderer.hpp"

#include <algorithm>
#include <cstddef>

namespace window {

using scene::Vec3;

namespace {

constexpr int shadowSize = 2048;
const Vec3 toLight = scene::normalized({-0.45, 1.0, 0.30});

const char* const header = "#version 330 core\n";

const char* const solidVertex = R"(
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 view;
uniform mat4 light;
uniform vec4 tile;     // scale and shift of the finished picture
uniform vec3 place;
uniform float facing;  // -1 turns the piece round
uniform vec2 spread;   // for outlines: how far the body grows, as a part of the picture
out vec3 at;
out vec3 up;
out vec3 lit;
void main() {
    vec3 turned = vec3(facing, 1.0, facing);
    at = position * turned + place;
    up = normal * turned;
    lit = (light * vec4(at, 1.0)).xyz * 0.5 + 0.5;
    vec4 p = view * vec4(at, 1.0);
    if (spread.x > 0.0) {
        vec2 side = (view * vec4(up, 0.0)).xy / spread;
        float n = length(side);
        if (n > 0.0) p.xy += side / n * spread * p.w;
    }
    gl_Position = vec4(p.xy * tile.xy + tile.zw * p.w, p.zw);
}
)";

const char* const solidFragment = R"(
in vec3 at;
in vec3 up;
in vec3 lit;
uniform int kind;  // 0: piece, 1: board, 2: one plain colour
uniform vec4 color;
uniform float shine;
uniform vec3 eye;
uniform vec3 toLight;
uniform sampler2DShadow shadowMap;
out vec4 result;

float random(vec2 p) { return fract(sin(dot(p, vec2(41.3, 289.1))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(random(i), random(i + vec2(1, 0)), f.x), mix(random(i + vec2(0, 1)), random(i + vec2(1, 1)), f.x), f.y);
}

/// Wood: long fibres, a little different on each square.
float fibres(vec2 p) {
#if DETAIL == 0
    return 1.0;
#else
    float n = noise(p * vec2(2.0, 26.0));
#if DETAIL == 2
    n = 0.6 * n + 0.4 * noise(p * vec2(6.0, 90.0));
#endif
    return 0.88 + 0.24 * n;
#endif
}

vec3 boardColor() {
    vec3 frame = vec3(0.060, 0.030, 0.018);
    vec2 p = at.xz;
    vec2 w = fwidth(p);
    if (up.y < 0.5) return frame;
    float edge = max(abs(p.x), abs(p.y)) - 4.0;
    vec3 rim = frame * fibres(p.yx * 0.7 + 9.0);
    float line = 1.0 - smoothstep(0.03, 0.03 + max(w.x, w.y), abs(edge - 0.03));
    rim = mix(rim, vec3(0.55, 0.36, 0.14), line);
    // The border between two squares is smooth over one pixel.
    vec2 s = clamp((abs(fract(p * 0.5 + 0.25) - 0.5) - 0.25) * 2.0 / max(w, 1e-6), -0.5, 0.5);
    float light = 0.5 + 2.0 * s.x * s.y;
    vec2 cell = floor(p);
    float grain = fibres(p + vec2(random(cell), random(cell + 7.0)) * 31.0);
    vec3 squares = mix(vec3(0.072, 0.150, 0.108), vec3(0.375, 0.230, 0.115), light) * grain;
    return mix(squares, rim, clamp(edge / max(max(w.x, w.y), 1e-6) + 0.5, 0.0, 1.0));
}

float daylight(vec3 n) {
#if DETAIL == 0
    return 1.0;
#else
    float slope = max(dot(n, toLight), 0.0);
    vec3 p = lit;
    p.z -= 0.0012 + 0.0025 * (1.0 - slope);
    float sum = 0.0;
    float texel = 1.1 / float(textureSize(shadowMap, 0).x);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y) sum += texture(shadowMap, vec3(p.xy + vec2(x, y) * texel, p.z));
    return sum / 9.0;
#endif
}

void main() {
    if (kind == 2) {
        result = color;
        return;
    }
    vec3 n = normalize(up);
    vec3 look = normalize(eye - at);
    vec3 base = kind == 1 ? boardColor() : color.rgb;
    float direct = max(dot(n, toLight), 0.0) * daylight(n);
    float sky = 0.60 + 0.14 * n.y;
    vec3 half_ = normalize(look + toLight);
    float highlight = pow(max(dot(n, half_), 0.0), 42.0) * direct * shine;
    float rim = pow(1.0 - max(dot(n, look), 0.0), 4.0) * shine * 0.35;
    vec3 c = base * (sky + 0.42 * direct) + vec3(1.0, 0.96, 0.88) * highlight + vec3(0.55, 0.62, 0.75) * rim * (kind == 1 ? 0.0 : 1.0);
    result = vec4(pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
)";

const char* const shadowVertex = R"(
layout(location = 0) in vec3 position;
uniform mat4 light;
uniform vec3 place;
uniform float facing;
void main() { gl_Position = light * vec4(position * vec3(facing, 1.0, facing) + place, 1.0); }
)";

const char* const shadowFragment = "void main() {}\n";

const char* const shapeVertex = R"(
layout(location = 0) in vec3 centre;
layout(location = 1) in vec3 along;
layout(location = 2) in vec3 across;
layout(location = 3) in vec4 measures;  // half length, half width, corner radius, border
layout(location = 4) in vec4 color;
uniform mat4 view;
uniform vec4 tile;
uniform float margin;
out vec2 at;
flat out vec4 form;
flat out vec4 paint;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
    at = corner * (measures.xy + margin);
    form = measures;
    paint = color;
    vec4 p = view * vec4(centre + along * at.x + across * at.y, 1.0);
    gl_Position = vec4(p.xy * tile.xy + tile.zw * p.w, p.zw);
}
)";

const char* const shapeFragment = R"(
in vec2 at;
flat in vec4 form;
flat in vec4 paint;
out vec4 result;
void main() {
    vec2 q = abs(at) - form.xy + form.z;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - form.z;
    // The direction in which the distance grows, and from it the width of one pixel in this direction.
    vec2 g = q.x > 0.0 && q.y > 0.0 ? normalize(q) : q.x > q.y ? vec2(1, 0) : vec2(0, 1);
    g *= vec2(at.x < 0.0 ? -1.0 : 1.0, at.y < 0.0 ? -1.0 : 1.0);
    vec2 dx = dFdx(at);
    vec2 dy = dFdy(at);
    float w = max(length(vec2(dot(g, dx), dot(g, dy))), 1e-6);
    float cover;
    if (form.w < 0.0) {
        float t = clamp(-d / form.x, 0.0, 1.0);
        cover = t * t * (3.0 - 2.0 * t);
    } else {
        if (form.w > 0.0) d = abs(d + form.w * 0.5) - form.w * 0.5;
        cover = clamp(0.5 - d / w, 0.0, 1.0);
    }
    if (cover <= 0.0) discard;
    result = vec4(paint.rgb, paint.a * cover);
}
)";

const char* const backgroundVertex = R"(
uniform vec4 tile;
out vec2 at;
void main() {
    at = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    gl_Position = vec4(at, 0.0, 1.0);
    at = (at - tile.zw) / tile.xy;
}
)";

const char* const backgroundFragment = R"(
in vec2 at;
out vec4 result;
void main() {
    float t = clamp(0.55 - 0.35 * at.y - 0.12 * dot(at, at), 0.0, 1.0);
    result = vec4(mix(vec3(0.10, 0.12, 0.17), vec3(0.36, 0.40, 0.47), t), 1.0);
}
)";

/// An upright view from the light on the ball that contains everything.
std::array<float, 16> makeLightMatrix() {
    const Vec3 right = scene::normalized(cross({0, 0, 1}, toLight));
    const Vec3 up = cross(toLight, right);
    constexpr double r = scene::boundingRadius;
    std::array<float, 16> m{};
    const auto column = [&](std::size_t i, double x, double y, double z) {
        m[4 * i] = static_cast<float>(x / r);
        m[4 * i + 1] = static_cast<float>(y / r);
        m[4 * i + 2] = static_cast<float>(-z / r);
    };
    column(0, right.x, up.x, toLight.x);
    column(1, right.y, up.y, toLight.y);
    column(2, right.z, up.z, toLight.z);
    m[15] = 1;
    return m;
}

const void* offset(std::size_t bytes) { return reinterpret_cast<const void*>(bytes); }

}  // namespace

unsigned Renderer::build(const char* name, const std::string& vertex, const std::string& fragment, std::string& error, std::string& details) {
    const std::string detail = "#define DETAIL " + std::to_string(static_cast<int>(quality_)) + "\n";
    const unsigned program = gl_.CreateProgram();
    bool good = program != 0;
    const auto log = [&](auto getLength, auto getText, unsigned object) {
        // The driver says how long the text is, with the final zero byte; only the text itself is wanted.
        int length = 0;
        (gl_.*getLength)(object, GL_INFO_LOG_LENGTH, &length);
        std::string text(static_cast<std::size_t>(std::max(length, 0)) + 1, '\0');
        int written = 0;
        (gl_.*getText)(object, static_cast<int>(text.size()), &written, text.data());
        text.resize(static_cast<std::size_t>(std::clamp(written, 0, static_cast<int>(text.size()) - 1)));
        return text;
    };
    unsigned shaders[2] = {gl_.CreateShader(GL_VERTEX_SHADER), gl_.CreateShader(GL_FRAGMENT_SHADER)};
    const std::string* sources[2] = {&vertex, &fragment};
    for (int i = 0; i < 2; ++i) {
        const char* parts[3] = {header, detail.c_str(), sources[i]->c_str()};
        gl_.ShaderSource(shaders[i], 3, parts, nullptr);
        gl_.CompileShader(shaders[i]);
        int compiled = 0;
        gl_.GetShaderiv(shaders[i], GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
            details += log(&Gl::GetShaderiv, &Gl::GetShaderInfoLog, shaders[i]);
            good = false;
        }
        gl_.AttachShader(program, shaders[i]);
    }
    if (good) {
        gl_.LinkProgram(program);
        int linked = 0;
        gl_.GetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            details += log(&Gl::GetProgramiv, &Gl::GetProgramInfoLog, program);
            good = false;
        }
    }
    for (unsigned shader : shaders) gl_.DeleteShader(shader);
    if (good) return program;
    error = std::string("the graphics driver does not accept the shader for ") + name;
    gl_.DeleteProgram(program);
    return 0;
}

Renderer::Body Renderer::upload(const scene::Mesh& mesh) {
    Body body;
    body.count = static_cast<int>(mesh.indices.size());
    gl_.GenVertexArrays(1, &body.array);
    gl_.BindVertexArray(body.array);
    gl_.GenBuffers(1, &body.vertices);
    gl_.BindBuffer(GL_ARRAY_BUFFER, body.vertices);
    gl_.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(scene::Vertex)), mesh.vertices.data(), GL_STATIC_DRAW);
    gl_.GenBuffers(1, &body.indices);
    gl_.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, body.indices);
    gl_.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)), mesh.indices.data(), GL_STATIC_DRAW);
    gl_.EnableVertexAttribArray(0);
    gl_.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(scene::Vertex), offset(offsetof(scene::Vertex, position)));
    gl_.EnableVertexAttribArray(1);
    gl_.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(scene::Vertex), offset(offsetof(scene::Vertex, normal)));
    return body;
}

bool Renderer::prepare(std::string& error, std::string& details) {
    const std::string missing = gl_.load();
    if (!missing.empty()) {
        error = "OpenGL 3.3 is not complete, " + missing + " is missing";
        return false;
    }
    solidProgram_ = build("the pieces", solidVertex, solidFragment, error, details);
    shapeProgram_ = build("texts and marks", shapeVertex, shapeFragment, error, details);
    backgroundProgram_ = build("the background", backgroundVertex, backgroundFragment, error, details);
    shadowProgram_ = build("the shadows", shadowVertex, shadowFragment, error, details);
    if (!error.empty()) return false;

    const scene::Detail detail = detailOf(quality_);
    for (std::size_t k = 0; k < 6; ++k) pieces_[k] = upload(scene::pieceMesh(static_cast<chess::Kind>(k), detail));
    board_ = upload(scene::boxMesh({-scene::boardHalf, -scene::boardThickness, -scene::boardHalf}, {scene::boardHalf, 0, scene::boardHalf}));

    gl_.GenVertexArrays(1, &emptyArray_);
    gl_.GenVertexArrays(1, &shapeArray_);
    gl_.GenBuffers(1, &shapeBuffer_);
    gl_.BindVertexArray(shapeArray_);
    gl_.BindBuffer(GL_ARRAY_BUFFER, shapeBuffer_);
    const auto attribute = [this](unsigned i, int size, std::size_t bytes) {
        gl_.EnableVertexAttribArray(i);
        gl_.VertexAttribPointer(i, size, GL_FLOAT, GL_FALSE, sizeof(play::Shape), offset(bytes));
        gl_.VertexAttribDivisor(i, 1);
    };
    attribute(0, 3, offsetof(play::Shape, centre));
    attribute(1, 3, offsetof(play::Shape, along));
    attribute(2, 3, offsetof(play::Shape, across));
    attribute(3, 4, offsetof(play::Shape, halfLength));
    attribute(4, 4, offsetof(play::Shape, color));

    lightMatrix_ = makeLightMatrix();
    if (quality_ != Quality::Low) {
        gl_.GenTextures(1, &shadowMap_);
        gl_.BindTexture(GL_TEXTURE_2D, shadowMap_);
        gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize, shadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        for (const auto& [name, value] : {std::pair{GL_TEXTURE_MIN_FILTER, GL_LINEAR}, {GL_TEXTURE_MAG_FILTER, GL_LINEAR},
                                          {GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE}, {GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE},
                                          {GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE}, {GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL}})
            gl_.TexParameteri(GL_TEXTURE_2D, static_cast<GLenum>(name), value);
        gl_.GenFramebuffers(1, &shadowTarget_);
        gl_.BindFramebuffer(GL_FRAMEBUFFER, shadowTarget_);
        gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowMap_, 0);
        gl_.DrawBuffer(GL_NONE);
        gl_.ReadBuffer(GL_NONE);
        const bool complete = gl_.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        gl_.BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!complete) {
            error = "the graphics driver cannot draw shadows, try --quality low";
            return false;
        }
    }
    gl_.Enable(GL_CULL_FACE);
    gl_.CullFace(GL_BACK);
    gl_.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (const unsigned code = takeGlError()) {
        error = "the graphics driver reports error " + std::to_string(code) + " while preparing";
        return false;
    }
    return true;
}

Renderer::~Renderer() {
    if (!gl_.Viewport) return;  // the functions were never loaded
    const auto remove = [this](Body& body) {
        gl_.DeleteVertexArrays(1, &body.array);
        gl_.DeleteBuffers(1, &body.vertices);
        gl_.DeleteBuffers(1, &body.indices);
    };
    for (Body& body : pieces_) remove(body);
    remove(board_);
    gl_.DeleteVertexArrays(1, &shapeArray_);
    gl_.DeleteVertexArrays(1, &emptyArray_);
    gl_.DeleteBuffers(1, &shapeBuffer_);
    gl_.DeleteFramebuffers(1, &shadowTarget_);
    gl_.DeleteTextures(1, &shadowMap_);
    for (unsigned program : {solidProgram_, shapeProgram_, backgroundProgram_, shadowProgram_}) gl_.DeleteProgram(program);
}

unsigned Renderer::takeGlError() {
    const unsigned first = gl_.GetError();
    for (int i = 0; i < 16 && gl_.GetError() != GL_NO_ERROR; ++i) {}
    return first;
}

void Renderer::drawBody(const Body& body) {
    gl_.BindVertexArray(body.array);
    gl_.DrawElements(GL_TRIANGLES, body.count, GL_UNSIGNED_INT, nullptr);
}

void Renderer::drawShadows(const play::Picture& picture) {
    gl_.BindFramebuffer(GL_FRAMEBUFFER, shadowTarget_);
    gl_.Viewport(0, 0, shadowSize, shadowSize);
    gl_.Disable(GL_SCISSOR_TEST);
    gl_.Enable(GL_DEPTH_TEST);
    gl_.DepthMask(GL_TRUE);
    gl_.Clear(GL_DEPTH_BUFFER_BIT);
    gl_.UseProgram(shadowProgram_);
    gl_.UniformMatrix4fv(place(shadowProgram_, "light"), 1, GL_FALSE, lightMatrix_.data());
    for (const play::PieceDrawing& piece : picture.pieces) {
        const float facing = piece.piece.color == chess::Color::White ? 1.0F : -1.0F;
        gl_.Uniform3f(place(shadowProgram_, "place"), static_cast<float>(piece.place.x), static_cast<float>(piece.place.y), static_cast<float>(piece.place.z));
        gl_.Uniform1f(place(shadowProgram_, "facing"), facing);
        drawBody(pieces_[static_cast<std::size_t>(index(piece.piece.kind))]);
    }
}

void Renderer::drawShapes(const std::vector<play::Shape>& shapes, const float matrix[16], const std::array<float, 4>& tile, float margin) {
    if (shapes.empty()) return;
    gl_.UseProgram(shapeProgram_);
    gl_.UniformMatrix4fv(place(shapeProgram_, "view"), 1, GL_FALSE, matrix);
    gl_.Uniform4f(place(shapeProgram_, "tile"), tile[0], tile[1], tile[2], tile[3]);
    gl_.Uniform1f(place(shapeProgram_, "margin"), margin);
    gl_.BindVertexArray(shapeArray_);
    gl_.BindBuffer(GL_ARRAY_BUFFER, shapeBuffer_);
    gl_.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(shapes.size() * sizeof(play::Shape)), shapes.data(), GL_STREAM_DRAW);
    gl_.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<int>(shapes.size()));
}

void Renderer::drawTile(const play::Picture& picture, const scene::View& view, int width, int height, const Tile& tile) {
    gl_.Viewport(0, 0, tile.width, tile.height);
    gl_.Disable(GL_SCISSOR_TEST);
    gl_.DepthMask(GL_TRUE);
    gl_.ClearColor(0.11F, 0.12F, 0.15F, 1);
    gl_.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // From the coordinates of the whole picture to those of the tile, both from -1 to 1.
    const double sx = static_cast<double>(width) / tile.width;
    const double sy = static_cast<double>(height) / tile.height;
    const double ox = static_cast<double>(width - 2 * tile.x - tile.width) / tile.width;
    const double oy = static_cast<double>(height - 2 * tile.y - tile.height) / tile.height;
    const std::array<float, 4> whole{static_cast<float>(sx), static_cast<float>(sy), static_cast<float>(ox), static_cast<float>(oy)};

    const scene::Rect& area = view.area();
    const int left = std::max(0, static_cast<int>(std::floor(area.x)) - tile.x);
    const int right = std::min(tile.width, static_cast<int>(std::ceil(area.right())) - tile.x);
    const int bottom = std::max(0, static_cast<int>(std::floor(height - area.bottom())) - tile.y);
    const int top = std::min(tile.height, static_cast<int>(std::ceil(height - area.y)) - tile.y);
    if (right > left && top > bottom) {
        // The board has only a part of the window for itself.
        const double ax = area.width / width;
        const double ay = area.height / height;
        const double cx = (2 * area.x + area.width) / width - 1;
        const double cy = 1 - (2 * area.y + area.height) / height;
        const std::array<float, 4> part{static_cast<float>(ax * sx), static_cast<float>(ay * sy), static_cast<float>(cx * sx + ox),
                                        static_cast<float>(cy * sy + oy)};
        gl_.Enable(GL_SCISSOR_TEST);
        gl_.Scissor(left, bottom, right - left, top - bottom);

        gl_.Disable(GL_DEPTH_TEST);
        gl_.UseProgram(backgroundProgram_);
        gl_.Uniform4f(place(backgroundProgram_, "tile"), part[0], part[1], part[2], part[3]);
        gl_.BindVertexArray(emptyArray_);
        gl_.DrawArrays(GL_TRIANGLES, 0, 3);

        float matrix[16];
        view.matrix(matrix);
        gl_.Enable(GL_DEPTH_TEST);
        gl_.UseProgram(solidProgram_);
        const auto uniform = [this](const char* name) { return place(solidProgram_, name); };
        gl_.UniformMatrix4fv(uniform("view"), 1, GL_FALSE, matrix);
        gl_.UniformMatrix4fv(uniform("light"), 1, GL_FALSE, lightMatrix_.data());
        gl_.Uniform4f(uniform("tile"), part[0], part[1], part[2], part[3]);
        gl_.Uniform3f(uniform("eye"), static_cast<float>(view.eye().x), static_cast<float>(view.eye().y), static_cast<float>(view.eye().z));
        gl_.Uniform3f(uniform("toLight"), static_cast<float>(toLight.x), static_cast<float>(toLight.y), static_cast<float>(toLight.z));
        gl_.Uniform1i(uniform("shadowMap"), 0);
        gl_.Uniform2f(uniform("spread"), 0, 0);
        gl_.Uniform3f(uniform("place"), 0, 0, 0);
        gl_.Uniform1f(uniform("facing"), 1);
        gl_.Uniform1i(uniform("kind"), 1);
        gl_.Uniform1f(uniform("shine"), 0.05F);
        if (shadowMap_) {
            gl_.ActiveTexture(GL_TEXTURE0);
            gl_.BindTexture(GL_TEXTURE_2D, shadowMap_);
        }
        drawBody(board_);

        gl_.Enable(GL_BLEND);
        gl_.DepthMask(GL_FALSE);
        gl_.Disable(GL_CULL_FACE);
        drawShapes(picture.marks, matrix, part, 0.03F);
        gl_.Enable(GL_CULL_FACE);
        gl_.DepthMask(GL_TRUE);
        gl_.Disable(GL_BLEND);

        gl_.UseProgram(solidProgram_);
        const auto drawPiece = [&](const play::PieceDrawing& piece) {
            gl_.Uniform3f(uniform("place"), static_cast<float>(piece.place.x), static_cast<float>(piece.place.y), static_cast<float>(piece.place.z));
            const float facing = piece.piece.color == chess::Color::White ? 1.0F : -1.0F;
            gl_.Uniform1f(uniform("facing"), facing);
            drawBody(pieces_[static_cast<std::size_t>(index(piece.piece.kind))]);
        };
        gl_.Uniform1i(uniform("kind"), 0);
        gl_.Enable(GL_STENCIL_TEST);
        gl_.StencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        for (const play::PieceDrawing& piece : picture.pieces) {
            if (piece.piece.color == chess::Color::White) {
                gl_.Uniform4f(uniform("color"), 0.97F, 0.89F, 0.72F, 1);
                gl_.Uniform1f(uniform("shine"), 0.22F);
            } else {
                gl_.Uniform4f(uniform("color"), 0.020F, 0.0125F, 0.012F, 1);
                gl_.Uniform1f(uniform("shine"), 0.30F);
            }
            gl_.StencilFunc(GL_ALWAYS, piece.outline ? 1 : 0, 0xff);
            drawPiece(piece);
        }
        // An outline is the same body, a little larger, drawn only where the body itself is not.
        const double pixels = std::max(2.0, std::min(area.width, area.height) / 210);
        gl_.Uniform1i(uniform("kind"), 2);
        gl_.Uniform2f(uniform("spread"), static_cast<float>(2 * pixels / area.width), static_cast<float>(2 * pixels / area.height));
        gl_.StencilFunc(GL_NOTEQUAL, 1, 0xff);
        gl_.StencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        for (const play::PieceDrawing& piece : picture.pieces) {
            if (!piece.outline) continue;
            const play::ColorValue& c = *piece.outline;
            gl_.Uniform4f(uniform("color"), c[0], c[1], c[2], c[3]);
            drawPiece(piece);
        }
        gl_.Disable(GL_STENCIL_TEST);
    }

    gl_.Disable(GL_SCISSOR_TEST);
    gl_.Disable(GL_DEPTH_TEST);
    gl_.Disable(GL_CULL_FACE);
    gl_.Enable(GL_BLEND);
    const float pixelMatrix[16] = {2.0F / static_cast<float>(width), 0, 0, 0, 0, -2.0F / static_cast<float>(height), 0, 0, 0, 0, 1, 0, -1, 1, 0, 1};
    drawShapes(picture.flat, pixelMatrix, whole, 1.0F);
    gl_.Disable(GL_BLEND);
    gl_.Enable(GL_CULL_FACE);
}

void Renderer::draw(const play::Picture& picture, const scene::View& view, int width, int height) {
    if (width <= 0 || height <= 0) return;
    if (shadowTarget_) drawShadows(picture);
    gl_.BindFramebuffer(GL_FRAMEBUFFER, 0);
    drawTile(picture, view, width, height, {0, 0, width, height});
}

bool Renderer::drawToMemory(const play::Picture& picture, const scene::View& view, int width, int height,
                            const std::function<void(const std::uint8_t* rows, int count)>& band, std::string& error) {
    constexpr int largest = 1024;
    const int tileWidth = std::min(width, largest);
    const int tileHeight = std::min(height, largest);
    int samples = 0;
    gl_.GetIntegerv(GL_MAX_SAMPLES, &samples);
    samples = std::min(samples, quality_ == Quality::Low ? 0 : quality_ == Quality::Normal ? 4 : 8);

    // Two targets: one with several samples for each pixel, and one with a single sample that can be read.
    unsigned targets[2] = {};
    unsigned buffers[3] = {};
    gl_.GenFramebuffers(2, targets);
    gl_.GenRenderbuffers(3, buffers);
    const auto attach = [&](unsigned buffer, GLenum format, int count, GLenum point) {
        gl_.BindRenderbuffer(GL_RENDERBUFFER, buffer);
        gl_.RenderbufferStorageMultisample(GL_RENDERBUFFER, count, format, tileWidth, tileHeight);
        gl_.FramebufferRenderbuffer(GL_FRAMEBUFFER, point, GL_RENDERBUFFER, buffer);
    };
    gl_.BindFramebuffer(GL_FRAMEBUFFER, targets[0]);
    attach(buffers[0], GL_RGBA8, samples, GL_COLOR_ATTACHMENT0);
    attach(buffers[1], GL_DEPTH24_STENCIL8, samples, GL_DEPTH_STENCIL_ATTACHMENT);
    bool good = gl_.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gl_.BindFramebuffer(GL_FRAMEBUFFER, targets[1]);
    attach(buffers[2], GL_RGBA8, 0, GL_COLOR_ATTACHMENT0);
    good = good && gl_.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    if (good) {
        if (shadowTarget_) drawShadows(picture);
        std::vector<std::uint8_t> rows(static_cast<std::size_t>(width) * static_cast<std::size_t>(tileHeight) * 3);
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(tileWidth) * static_cast<std::size_t>(tileHeight) * 3);
        gl_.PixelStorei(GL_PACK_ALIGNMENT, 1);
        for (int top = 0; top < height; top += tileHeight) {
            const int count = std::min(tileHeight, height - top);
            for (int x = 0; x < width; x += tileWidth) {
                const Tile tile{x, height - top - count, std::min(tileWidth, width - x), count};
                gl_.BindFramebuffer(GL_FRAMEBUFFER, targets[0]);
                drawTile(picture, view, width, height, tile);
                gl_.BindFramebuffer(GL_READ_FRAMEBUFFER, targets[0]);
                gl_.BindFramebuffer(GL_DRAW_FRAMEBUFFER, targets[1]);
                gl_.BlitFramebuffer(0, 0, tile.width, tile.height, 0, 0, tile.width, tile.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                gl_.BindFramebuffer(GL_READ_FRAMEBUFFER, targets[1]);
                gl_.ReadPixels(0, 0, tile.width, tile.height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
                const std::size_t length = static_cast<std::size_t>(tile.width) * 3;
                for (int row = 0; row < count; ++row) {
                    // OpenGL counts rows from the bottom.
                    const std::uint8_t* from = pixels.data() + length * static_cast<std::size_t>(count - 1 - row);
                    std::copy(from, from + length, rows.data() + (static_cast<std::size_t>(row) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3);
                }
            }
            band(rows.data(), count);
        }
    }
    gl_.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl_.DeleteFramebuffers(2, targets);
    gl_.DeleteRenderbuffers(3, buffers);
    const unsigned code = takeGlError();
    if (!good) error = "the graphics driver cannot draw into memory";
    else if (code) error = "the graphics driver reports error " + std::to_string(code);
    return error.empty();
}

}  // namespace window
