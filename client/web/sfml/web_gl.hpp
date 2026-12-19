// WebGL2 backend for the subset of SFML the client uses (see client/web/README.md).
// A single shader program reproduces the OpenGL fixed pipeline that SFML uses on desktop:
// view projection, model transform, texture matrix (pixel coordinates, RenderTexture
// flipping), vertex color multiplied by the texture.
#pragma once

#include <GLES3/gl3.h>

#include <array>

namespace sf::web {

struct Gl {
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint u_proj = -1, u_model = -1, u_texm = -1, u_use_tex = -1, u_tex = -1;
};

// Shared program and buffers (created on first call, requires a current WebGL context).
Gl& gl();

// Like native SFML (hidden context), creates the canvas WebGL2 context when first needed: a
// RenderTexture or a Texture may be used before any window (offline screenshots).
void ensure_context(bool antialias = false);

// Framebuffer currently targeted by SFML rendering (0: the canvas).
void bind_framebuffer(GLuint fbo);
GLuint current_framebuffer();
// A deleted framebuffer is no longer 'bound' (its id may be reused).
void forget_framebuffer(GLuint fbo);

using Matrix = std::array<float, 16>;
inline constexpr Matrix kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

}  // namespace sf::web
