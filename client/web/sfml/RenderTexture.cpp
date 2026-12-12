// sf::RenderTexture pour le navigateur : un framebuffer WebGL2 dont la texture de couleur est
// sf::Texture. Comme l'implémentation FBO de SFML 3.0.2, les pixels sont « retournés » (ligne 0 = bas) :
// la matrice de texture de RenderTarget en tient compte (m_pixelsFlipped). Pas d'anticrénelage
// multi-échantillon (le client n'en demande pas pour ses RenderTexture).
#include "web_gl.hpp"

#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/System/Err.hpp>
#include <SFML/System/Exception.hpp>

#include <ostream>

namespace sf {

namespace priv {
class RenderTextureImpl {
public:
    GLuint fbo = 0;
    ~RenderTextureImpl() {
        if (!fbo) return;
        web::forget_framebuffer(fbo);
        glDeleteFramebuffers(1, &fbo);
    }
};
}  // namespace priv

RenderTexture::RenderTexture() = default;

RenderTexture::RenderTexture(Vector2u size, const ContextSettings& settings) {
    if (!resize(size, settings)) throw Exception("Failed to create render texture");
}

RenderTexture::~RenderTexture() = default;

RenderTexture::RenderTexture(RenderTexture&&) noexcept = default;

RenderTexture& RenderTexture::operator=(RenderTexture&&) noexcept = default;

bool RenderTexture::resize(Vector2u size, const ContextSettings& settings) {
    web::ensure_context();
    if (!m_texture.resize(size, settings.sRgbCapable)) {
        err() << "Impossible de créer la texture cible de la RenderTexture" << std::endl;
        return false;
    }
    m_texture.m_pixelsFlipped = true;
    m_texture.m_fboAttachment = true;
    if (!m_impl) m_impl = std::make_unique<priv::RenderTextureImpl>();
    if (!m_impl->fbo) glGenFramebuffers(1, &m_impl->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_impl->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture.m_texture, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, web::current_framebuffer());
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        err() << "Framebuffer WebGL incomplet (" << status << ")" << std::endl;
        return false;
    }
    RenderTarget::initialize();
    return true;
}

unsigned int RenderTexture::getMaximumAntiAliasingLevel() { return 0; }

void RenderTexture::setSmooth(bool smooth) { m_texture.setSmooth(smooth); }

bool RenderTexture::isSmooth() const { return m_texture.isSmooth(); }

void RenderTexture::setRepeated(bool repeated) { m_texture.setRepeated(repeated); }

bool RenderTexture::isRepeated() const { return m_texture.isRepeated(); }

bool RenderTexture::generateMipmap() { return m_texture.generateMipmap(); }

bool RenderTexture::setActive(bool active) {
    if (!m_impl) return false;
    web::bind_framebuffer(active ? m_impl->fbo : 0);
    return true;
}

void RenderTexture::display() {
    // WebGL2 : le framebuffer écrit directement dans la texture ; on la marque modifiée pour que les
    // tracés suivants ne réutilisent pas d'état mis en cache.
    m_texture.m_cacheId = m_texture.m_cacheId + 1;
    if (m_texture.m_hasMipmap) (void)m_texture.generateMipmap();
}

Vector2u RenderTexture::getSize() const { return m_texture.getSize(); }

bool RenderTexture::isSrgb() const { return false; }

const Texture& RenderTexture::getTexture() const { return m_texture; }

}  // namespace sf
