// Backend WebGL2 du sous-ensemble de SFML utilisé par le client (voir client/web/README.md).
// Un seul programme de shader reproduit le pipeline fixe d'OpenGL que SFML utilise sur ordinateur :
// projection de la vue, transformation du modèle, matrice de texture (coordonnées en pixels,
// retournement des RenderTexture), couleur des sommets multipliée par la texture.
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

// Programme et tampons partagés (créés au premier appel, contexte WebGL courant requis).
Gl& gl();

// Comme SFML en natif (contexte caché), crée le contexte WebGL2 du canvas au premier besoin : une
// RenderTexture ou une Texture peut servir avant toute fenêtre (captures hors-ligne).
void ensure_context(bool antialias = false);

// Framebuffer actuellement visé par le rendu SFML (0 : le canvas).
void bind_framebuffer(GLuint fbo);
GLuint current_framebuffer();
// Un framebuffer supprimé n'est plus « lié » (son numéro peut être réattribué).
void forget_framebuffer(GLuint fbo);

using Matrix = std::array<float, 16>;
inline constexpr Matrix kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

}  // namespace sf::web
