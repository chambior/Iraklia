// sf::RenderTarget for the browser (WebGL2). Same behavior as
// SFML 3.0.2 src/SFML/Graphics/RenderTarget.cpp, whose view and coordinate conversion functions
// are taken as is (zlib/png license, (C) Laurent Gomila and contributors,
// see client/web/README.md). Only the OpenGL "fixed pipeline" part is replaced by web_gl.
#include "web_gl.hpp"

#include <SFML/Graphics/Drawable.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <SFML/Graphics/VertexBuffer.hpp>
#include <SFML/System/Err.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ostream>

namespace sf::web {

namespace {
GLuint g_framebuffer = 0;

GLuint compile(GLenum type, const char* src) {
    const GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        sf::err() << "shader WebGL : " << log << std::endl;
    }
    return s;
}

constexpr const char* kVertex = R"(#version 300 es
in vec2 a_pos;
in vec4 a_color;
in vec2 a_tex;
uniform mat4 u_proj;
uniform mat4 u_model;
uniform mat4 u_texm;
out vec4 v_color;
out vec2 v_tex;
void main() {
    gl_Position = u_proj * u_model * vec4(a_pos, 0.0, 1.0);
    gl_PointSize = 1.0;
    v_color = a_color;
    v_tex = (u_texm * vec4(a_tex, 0.0, 1.0)).xy;
}
)";

constexpr const char* kFragment = R"(#version 300 es
precision highp float;
in vec4 v_color;
in vec2 v_tex;
uniform sampler2D u_tex;
uniform bool u_use_tex;
out vec4 o_color;
void main() {
    o_color = u_use_tex ? v_color * texture(u_tex, v_tex) : v_color;
}
)";
}  // namespace

Gl& gl() {
    static Gl g;
    if (g.program) return g;
    g.program = glCreateProgram();
    glAttachShader(g.program, compile(GL_VERTEX_SHADER, kVertex));
    glAttachShader(g.program, compile(GL_FRAGMENT_SHADER, kFragment));
    glBindAttribLocation(g.program, 0, "a_pos");
    glBindAttribLocation(g.program, 1, "a_color");
    glBindAttribLocation(g.program, 2, "a_tex");
    glLinkProgram(g.program);
    GLint linked = 0;
    glGetProgramiv(g.program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024];
        glGetProgramInfoLog(g.program, sizeof log, nullptr, log);
        sf::err() << "programme WebGL : " << log << std::endl;
    }
    g.u_proj = glGetUniformLocation(g.program, "u_proj");
    g.u_model = glGetUniformLocation(g.program, "u_model");
    g.u_texm = glGetUniformLocation(g.program, "u_texm");
    g.u_use_tex = glGetUniformLocation(g.program, "u_use_tex");
    g.u_tex = glGetUniformLocation(g.program, "u_tex");
    glUseProgram(g.program);
    glUniform1i(g.u_tex, 0);  // a single texture unit: set once and for all
    glGenVertexArrays(1, &g.vao);
    glGenBuffers(1, &g.vbo);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    // sf::Vertex: position (2 floats), color (4 bytes), texture coordinates (2 floats)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(sf::Vertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(sf::Vertex), reinterpret_cast<void*>(8));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(sf::Vertex), reinterpret_cast<void*>(12));
    glBindVertexArray(0);
    return g;
}

void bind_framebuffer(GLuint fbo) {
    // Only this backend switches framebuffers (ImGui draws into the bound one): no need to
    // rebind the one already bound.
    if (fbo == g_framebuffer) return;
    g_framebuffer = fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
}

GLuint current_framebuffer() { return g_framebuffer; }

void forget_framebuffer(GLuint fbo) {
    if (fbo == g_framebuffer) {
        g_framebuffer = 0;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
}

}  // namespace sf::web

namespace sf {

namespace {
std::uint64_t next_target_id() {
    static std::atomic<std::uint64_t> id{1};
    return id++;
}

GLenum blend_factor(BlendMode::Factor f) {
    switch (f) {
        case BlendMode::Factor::Zero: return GL_ZERO;
        case BlendMode::Factor::One: return GL_ONE;
        case BlendMode::Factor::SrcColor: return GL_SRC_COLOR;
        case BlendMode::Factor::OneMinusSrcColor: return GL_ONE_MINUS_SRC_COLOR;
        case BlendMode::Factor::DstColor: return GL_DST_COLOR;
        case BlendMode::Factor::OneMinusDstColor: return GL_ONE_MINUS_DST_COLOR;
        case BlendMode::Factor::SrcAlpha: return GL_SRC_ALPHA;
        case BlendMode::Factor::OneMinusSrcAlpha: return GL_ONE_MINUS_SRC_ALPHA;
        case BlendMode::Factor::DstAlpha: return GL_DST_ALPHA;
        case BlendMode::Factor::OneMinusDstAlpha: return GL_ONE_MINUS_DST_ALPHA;
    }
    return GL_ONE;
}

GLenum blend_equation(BlendMode::Equation e) {
    switch (e) {
        case BlendMode::Equation::Add: return GL_FUNC_ADD;
        case BlendMode::Equation::Subtract: return GL_FUNC_SUBTRACT;
        case BlendMode::Equation::ReverseSubtract: return GL_FUNC_REVERSE_SUBTRACT;
        case BlendMode::Equation::Min: return GL_MIN;
        case BlendMode::Equation::Max: return GL_MAX;
    }
    return GL_FUNC_ADD;
}

// Same matrix as sf::Texture::bind: pixel coordinates scaled to [0, 1], Y inverted for
// RenderTexture textures (flipped pixels).
web::Matrix texture_matrix(const Texture& texture, CoordinateType type) {
    web::Matrix m = web::kIdentity;
    const auto size = texture.getSize();
    if (type == CoordinateType::Pixels) {
        m[0] = 1.f / static_cast<float>(size.x);
        m[5] = 1.f / static_cast<float>(size.y);
    }
    return m;
}
}  // namespace

// sf::Texture's private fields (m_pixelsFlipped, m_texture) are not accessible from here:
// RenderTarget is a friend of Texture, so we go through this member function.
void RenderTarget::applyTexture(const Texture* texture, CoordinateType coordinateType) {
    const auto& g = web::gl();
    if (!texture || !texture->m_texture) {
        // No texture bound: otherwise WebGL rejects the draw if the last bound texture is the one
        // of the target RenderTexture (framebuffer ↔ texture feedback loop).
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glUniform1i(g.u_use_tex, 0);
        glUniformMatrix4fv(g.u_texm, 1, GL_FALSE, web::kIdentity.data());
        m_cache.lastTextureId = 0;
        return;
    }
    web::Matrix m = texture_matrix(*texture, coordinateType);
    if (texture->m_pixelsFlipped) {
        m[5] = -m[5];
        m[13] = 1.f;  // public size = actual size (WebGL2: no power-of-2 padding)
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture->m_texture);
    glUniform1i(g.u_use_tex, 1);
    glUniformMatrix4fv(g.u_texm, 1, GL_FALSE, m.data());
    m_cache.lastTextureId = texture->m_cacheId;
    m_cache.lastCoordinateType = coordinateType;
}

void RenderTarget::clear(Color color) {
    if (!setActive(true)) return;
    glDisable(GL_SCISSOR_TEST);
    if (m_view.getScissor() != FloatRect({0, 0}, {1, 1})) {
        applyCurrentView();  // SFML only clears the scissor area
    }
    glClearColor(color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f);
    glClear(GL_COLOR_BUFFER_BIT);
}

void RenderTarget::clearStencil(StencilValue) {
    // the client does not use the stencil
}

void RenderTarget::clear(Color color, StencilValue) { clear(color); }

void RenderTarget::setView(const View& view) {
    m_view = view;
    m_cache.viewChanged = true;
}

const View& RenderTarget::getView() const { return m_view; }

const View& RenderTarget::getDefaultView() const { return m_defaultView; }

IntRect RenderTarget::getViewport(const View& view) const {
    const auto [width, height] = Vector2f(getSize());
    const FloatRect& viewport = view.getViewport();
    return IntRect(Rect<long>({std::lround(width * viewport.position.x), std::lround(height * viewport.position.y)},
                              {std::lround(width * viewport.size.x), std::lround(height * viewport.size.y)}));
}

IntRect RenderTarget::getScissor(const View& view) const {
    const auto [width, height] = Vector2f(getSize());
    const FloatRect& scissor = view.getScissor();
    return IntRect(Rect<long>({std::lround(width * scissor.position.x), std::lround(height * scissor.position.y)},
                              {std::lround(width * scissor.size.x), std::lround(height * scissor.size.y)}));
}

Vector2f RenderTarget::mapPixelToCoords(Vector2i point) const { return mapPixelToCoords(point, getView()); }

Vector2f RenderTarget::mapPixelToCoords(Vector2i point, const View& view) const {
    const FloatRect viewport = FloatRect(getViewport(view));
    const Vector2f normalized =
        Vector2f(-1, 1) + Vector2f(2, -2).componentWiseMul(Vector2f(point) - viewport.position).componentWiseDiv(viewport.size);
    return view.getInverseTransform().transformPoint(normalized);
}

Vector2i RenderTarget::mapCoordsToPixel(Vector2f point) const { return mapCoordsToPixel(point, getView()); }

Vector2i RenderTarget::mapCoordsToPixel(Vector2f point, const View& view) const {
    const Vector2f normalized = view.getTransform().transformPoint(point);
    const FloatRect viewport = FloatRect(getViewport(view));
    return Vector2i((normalized.componentWiseMul({1, -1}) + sf::Vector2f(1, 1)).componentWiseDiv({2, 2}).componentWiseMul(viewport.size) +
                    viewport.position);
}

void RenderTarget::draw(const Drawable& drawable, const RenderStates& states) { drawable.draw(*this, states); }

void RenderTarget::draw(const Vertex* vertices, std::size_t vertexCount, PrimitiveType type, const RenderStates& states) {
    if (!vertices || vertexCount == 0) return;
    if (!setActive(true)) return;
    setupDraw(false, states);
    const auto& g = web::gl();
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    // The buffer only grows; later draws write only their own vertices into it.
    static GLsizeiptr capacity = 0;
    const auto bytes = static_cast<GLsizeiptr>(vertexCount * sizeof(Vertex));
    if (bytes > capacity) {
        capacity = std::max<GLsizeiptr>(bytes, capacity * 2);
        glBufferData(GL_ARRAY_BUFFER, capacity, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, vertices);
    drawPrimitives(type, 0, vertexCount);
    cleanupDraw(states);
}

void RenderTarget::draw(const VertexBuffer&, const RenderStates&) {
    err() << "sf::VertexBuffer n'est pas pris en charge par le backend WebGL" << std::endl;
}

void RenderTarget::draw(const VertexBuffer&, std::size_t, std::size_t, const RenderStates&) {
    err() << "sf::VertexBuffer n'est pas pris en charge par le backend WebGL" << std::endl;
}

bool RenderTarget::isSrgb() const { return false; }

bool RenderTarget::setActive(bool) { return true; }

// ImGui and SFML share the context: each SFML draw resets all its state (see setupDraw).
void RenderTarget::pushGLStates() {}
void RenderTarget::popGLStates() {}
void RenderTarget::resetGLStates() { m_cache.glStatesSet = true; }

void RenderTarget::initialize() {
    m_defaultView = View(FloatRect({0, 0}, Vector2f(getSize())));
    m_view = m_defaultView;
    m_cache.glStatesSet = false;
    m_id = next_target_id();
}

void RenderTarget::applyCurrentView() {
    const IntRect viewport = getViewport(m_view);
    const int top = static_cast<int>(getSize().y) - (viewport.position.y + viewport.size.y);
    glViewport(viewport.position.x, top, viewport.size.x, viewport.size.y);
    if (m_view.getScissor() == FloatRect({0, 0}, {1, 1})) {
        glDisable(GL_SCISSOR_TEST);
    } else {
        const IntRect s = getScissor(m_view);
        glScissor(s.position.x, static_cast<int>(getSize().y) - (s.position.y + s.size.y), s.size.x, s.size.y);
        glEnable(GL_SCISSOR_TEST);
    }
    glUniformMatrix4fv(web::gl().u_proj, 1, GL_FALSE, m_view.getTransform().getMatrix());
    m_cache.viewChanged = false;
}

void RenderTarget::applyBlendMode(const BlendMode& mode) {
    glEnable(GL_BLEND);
    glBlendFuncSeparate(blend_factor(mode.colorSrcFactor), blend_factor(mode.colorDstFactor),
                        blend_factor(mode.alphaSrcFactor), blend_factor(mode.alphaDstFactor));
    glBlendEquationSeparate(blend_equation(mode.colorEquation), blend_equation(mode.alphaEquation));
    m_cache.lastBlendMode = mode;
}

void RenderTarget::applyStencilMode(const StencilMode&) {}

void RenderTarget::applyTransform(const Transform& transform) {
    glUniformMatrix4fv(web::gl().u_model, 1, GL_FALSE, transform.getMatrix());
}

void RenderTarget::applyShader(const Shader*) {}

// All state is reset on every draw: ImGui (imgui_impl_opengl3) changes the program, the
// texture, the blending and the viewport between two SFML draws.
void RenderTarget::setupDraw(bool, const RenderStates& states) {
    const auto& g = web::gl();
    glUseProgram(g.program);
    glBindVertexArray(g.vao);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    applyTransform(states.transform);
    applyCurrentView();
    applyBlendMode(states.blendMode);
    applyTexture(states.texture, states.coordinateType);
}

void RenderTarget::drawPrimitives(PrimitiveType type, std::size_t firstVertex, std::size_t vertexCount) {
    static constexpr GLenum modes[] = {GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};
    glDrawArrays(modes[static_cast<int>(type)], static_cast<GLint>(firstVertex), static_cast<GLsizei>(vertexCount));
}

void RenderTarget::cleanupDraw(const RenderStates&) { glBindVertexArray(0); }

}  // namespace sf
