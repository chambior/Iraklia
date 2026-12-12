// sf::Texture pour le navigateur (WebGL2). Même API et même comportement que SFML 3.0.2
// (src/SFML/Graphics/Texture.cpp, licence zlib/png) ; WebGL2 accepte les tailles qui ne sont pas des
// puissances de 2 : taille réelle = taille publique, sans remplissage.
#include "web_gl.hpp"

#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <SFML/System/Err.hpp>
#include <SFML/System/Exception.hpp>
#include <SFML/System/InputStream.hpp>

#include <atomic>
#include <ostream>
#include <utility>
#include <vector>

namespace sf {

namespace {
std::uint64_t next_cache_id() {
    static std::atomic<std::uint64_t> id{1};
    return id++;
}

// Lit les pixels d'une texture (RGBA, ligne 0 = bas de l'image OpenGL).
std::vector<std::uint8_t> read_pixels(GLuint texture, Vector2u size) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(size.x) * size.y * 4);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glReadPixels(0, 0, static_cast<GLsizei>(size.x), static_cast<GLsizei>(size.y), GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_FRAMEBUFFER, web::current_framebuffer());
    glDeleteFramebuffers(1, &fbo);
    return pixels;
}
}  // namespace

Texture::Texture() : m_cacheId(next_cache_id()) {}

Texture::Texture(const std::filesystem::path& filename, bool sRgb) : Texture() {
    if (!loadFromFile(filename, sRgb)) throw Exception("Failed to load texture from file");
}
Texture::Texture(const std::filesystem::path& filename, bool sRgb, const IntRect& area) : Texture() {
    if (!loadFromFile(filename, sRgb, area)) throw Exception("Failed to load texture from file");
}
Texture::Texture(const void* data, std::size_t size, bool sRgb) : Texture() {
    if (!loadFromMemory(data, size, sRgb)) throw Exception("Failed to load texture from memory");
}
Texture::Texture(const void* data, std::size_t size, bool sRgb, const IntRect& area) : Texture() {
    if (!loadFromMemory(data, size, sRgb, area)) throw Exception("Failed to load texture from memory");
}
Texture::Texture(InputStream& stream, bool sRgb) : Texture() {
    if (!loadFromStream(stream, sRgb)) throw Exception("Failed to load texture from stream");
}
Texture::Texture(InputStream& stream, bool sRgb, const IntRect& area) : Texture() {
    if (!loadFromStream(stream, sRgb, area)) throw Exception("Failed to load texture from stream");
}
Texture::Texture(const Image& image, bool sRgb) : Texture() {
    if (!loadFromImage(image, sRgb)) throw Exception("Failed to load texture from image");
}
Texture::Texture(const Image& image, bool sRgb, const IntRect& area) : Texture() {
    if (!loadFromImage(image, sRgb, area)) throw Exception("Failed to load texture from image");
}
Texture::Texture(Vector2u size, bool sRgb) : Texture() {
    if (!resize(size, sRgb)) throw Exception("Failed to create texture");
}

Texture::Texture(const Texture& copy) : Texture() {
    m_isSmooth = copy.m_isSmooth;
    m_sRgb = copy.m_sRgb;
    m_isRepeated = copy.m_isRepeated;
    if (copy.m_texture && resize(copy.getSize(), copy.m_sRgb)) update(copy);
}

Texture& Texture::operator=(const Texture& right) {
    Texture temp(right);
    swap(temp);
    return *this;
}

Texture::Texture(Texture&& right) noexcept : Texture() { swap(right); }

Texture& Texture::operator=(Texture&& right) noexcept {
    Texture temp(std::move(right));
    swap(temp);
    return *this;
}

Texture::~Texture() {
    if (m_texture) {
        const GLuint t = m_texture;
        glDeleteTextures(1, &t);
    }
}

bool Texture::resize(Vector2u size, bool sRgb) {
    web::ensure_context();
    if (size.x == 0 || size.y == 0 || size.x > getMaximumSize() || size.y > getMaximumSize()) {
        err() << "Failed to resize texture, invalid size (" << size.x << "x" << size.y << ")" << std::endl;
        return false;
    }
    m_size = size;
    m_actualSize = size;
    m_pixelsFlipped = false;
    m_fboAttachment = false;
    m_sRgb = sRgb;
    if (!m_texture) {
        GLuint t = 0;
        glGenTextures(1, &t);
        m_texture = t;
    }
    m_cacheId = next_cache_id();
    m_hasMipmap = false;
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(size.x), static_cast<GLsizei>(size.y), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, m_isRepeated ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, m_isRepeated ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
    return true;
}

bool Texture::loadFromFile(const std::filesystem::path& filename, bool sRgb, const IntRect& area) {
    Image image;
    return image.loadFromFile(filename) && loadFromImage(image, sRgb, area);
}

bool Texture::loadFromMemory(const void* data, std::size_t size, bool sRgb, const IntRect& area) {
    Image image;
    return image.loadFromMemory(data, size) && loadFromImage(image, sRgb, area);
}

bool Texture::loadFromStream(InputStream& stream, bool sRgb, const IntRect& area) {
    Image image;
    return image.loadFromStream(stream) && loadFromImage(image, sRgb, area);
}

bool Texture::loadFromImage(const Image& image, bool sRgb, const IntRect& area) {
    const auto [width, height] = Vector2i(image.getSize());
    if (area.size.x == 0 || area.size.y == 0 ||
        (area.position.x <= 0 && area.position.y <= 0 && area.size.x >= width && area.size.y >= height)) {
        if (!resize(image.getSize(), sRgb)) return false;
        update(image);
        return true;
    }
    // Sous-rectangle, borné à l'image (même règle que SFML).
    IntRect rect = area;
    rect.position.x = std::max(rect.position.x, 0);
    rect.position.y = std::max(rect.position.y, 0);
    rect.size.x = std::min(rect.size.x, width - rect.position.x);
    rect.size.y = std::min(rect.size.y, height - rect.position.y);
    if (!resize(Vector2u(rect.size), sRgb)) return false;
    const std::uint8_t* pixels = image.getPixelsPtr() + 4 * (rect.position.x + (width * rect.position.y));
    glBindTexture(GL_TEXTURE_2D, m_texture);
    for (int i = 0; i < rect.size.y; ++i) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, i, rect.size.x, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        pixels += 4 * width;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
    m_hasMipmap = false;
    return true;
}

Vector2u Texture::getSize() const { return m_size; }

Image Texture::copyToImage() const {
    if (!m_texture) return {};
    std::vector<std::uint8_t> pixels = read_pixels(m_texture, m_size);
    if (!m_pixelsFlipped) {
        // texture chargée normalement : la ligne 0 lue est la première ligne de l'image
        return Image(m_size, pixels.data());
    }
    // texture de RenderTexture : la ligne 0 lue est le bas de l'image
    std::vector<std::uint8_t> flipped(pixels.size());
    const std::size_t row = static_cast<std::size_t>(m_size.x) * 4;
    for (unsigned y = 0; y < m_size.y; ++y)
        std::copy_n(pixels.data() + (m_size.y - 1 - y) * row, row, flipped.data() + y * row);
    return Image(m_size, flipped.data());
}

void Texture::update(const std::uint8_t* pixels) { update(pixels, m_size, {0, 0}); }

void Texture::update(const std::uint8_t* pixels, Vector2u size, Vector2u dest) {
    if (!pixels || !m_texture) return;
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(dest.x), static_cast<GLint>(dest.y), static_cast<GLsizei>(size.x),
                    static_cast<GLsizei>(size.y), GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
    m_hasMipmap = false;
    m_pixelsFlipped = false;
    m_cacheId = next_cache_id();
}

void Texture::update(const Texture& texture) { update(texture, {0, 0}); }

void Texture::update(const Texture& texture, Vector2u dest) {
    if (!m_texture || !texture.m_texture) return;
    const Image image = texture.copyToImage();
    update(image, dest);
}

void Texture::update(const Image& image) { update(image.getPixelsPtr(), image.getSize(), {0, 0}); }

void Texture::update(const Image& image, Vector2u dest) { update(image.getPixelsPtr(), image.getSize(), dest); }

void Texture::update(const Window&) { err() << "Texture::update(Window) n'est pas pris en charge par le backend WebGL" << std::endl; }

void Texture::update(const Window&, Vector2u) {
    err() << "Texture::update(Window) n'est pas pris en charge par le backend WebGL" << std::endl;
}

void Texture::setSmooth(bool smooth) {
    if (smooth == m_isSmooth) return;
    m_isSmooth = smooth;
    if (!m_texture) return;
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
    if (m_hasMipmap)
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR);
    else
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
}

bool Texture::isSmooth() const { return m_isSmooth; }

bool Texture::isSrgb() const { return m_sRgb; }

void Texture::setRepeated(bool repeated) {
    if (repeated == m_isRepeated) return;
    m_isRepeated = repeated;
    if (!m_texture) return;
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, m_isRepeated ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, m_isRepeated ? GL_REPEAT : GL_CLAMP_TO_EDGE);
}

bool Texture::isRepeated() const { return m_isRepeated; }

bool Texture::generateMipmap() {
    if (!m_texture) return false;
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR);
    m_hasMipmap = true;
    return true;
}

void Texture::invalidateMipmap() {
    if (!m_hasMipmap) return;
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_isSmooth ? GL_LINEAR : GL_NEAREST);
    m_hasMipmap = false;
}

void Texture::bind(const Texture* texture, CoordinateType) {
    glBindTexture(GL_TEXTURE_2D, texture ? texture->m_texture : 0);
}

unsigned int Texture::getMaximumSize() {
    static const unsigned int size = [] {
        GLint value = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &value);
        return value > 0 ? static_cast<unsigned int>(value) : 4096u;
    }();
    return size;
}

void Texture::swap(Texture& right) noexcept {
    std::swap(m_size, right.m_size);
    std::swap(m_actualSize, right.m_actualSize);
    std::swap(m_texture, right.m_texture);
    std::swap(m_isSmooth, right.m_isSmooth);
    std::swap(m_sRgb, right.m_sRgb);
    std::swap(m_isRepeated, right.m_isRepeated);
    std::swap(m_pixelsFlipped, right.m_pixelsFlipped);
    std::swap(m_fboAttachment, right.m_fboAttachment);
    std::swap(m_hasMipmap, right.m_hasMipmap);
    m_cacheId = next_cache_id();
    right.m_cacheId = next_cache_id();
}

unsigned int Texture::getNativeHandle() const { return m_texture; }

unsigned int Texture::getValidSize(unsigned int size) { return size; }

void swap(Texture& left, Texture& right) noexcept { left.swap(right); }

}  // namespace sf
