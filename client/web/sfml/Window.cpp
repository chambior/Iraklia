// Fenêtre SFML dans le navigateur : sf::WindowBase, sf::Window, sf::RenderWindow sur un <canvas>
// (#canvas) avec un contexte WebGL2, les événements DOM traduits en sf::Event, sf::Mouse et
// sf::VideoMode. La boucle principale du client (while (window.isOpen()) …) est gardée telle quelle :
// display() rend la main au navigateur (ASYNCIFY, emscripten_sleep) le temps d'afficher l'image.
#include "web_gl.hpp"

#include <SFML/Graphics/RenderWindow.hpp>
#include <SFML/Window/Event.hpp>
#include <SFML/Window/GlResource.hpp>
#include <SFML/Window/Keyboard.hpp>
#include <SFML/Window/Mouse.hpp>
#include <SFML/Window/VideoMode.hpp>
#include <SFML/Window/Window.hpp>
#include <SFML/Window/WindowBase.hpp>

#include <emscripten.h>
#include <emscripten/html5.h>

#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>

namespace sf {

namespace priv {
// État de la fenêtre unique (un seul canvas par page).
class WindowImpl {
public:
    std::deque<Event> events;
    Vector2u size{};
    Vector2i mouse{};
    bool open = false;
    bool focus = true;
};
class GlContext {
public:
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE handle = 0;
    ContextSettings settings;
};
}  // namespace priv

namespace {
constexpr const char* kCanvas = "#canvas";
priv::WindowImpl* g_window = nullptr;  // la fenêtre ouverte (pour les callbacks DOM et sf::Mouse)
bool g_mouse_buttons[5] = {};

// Pixels réels de l'écran par pixel CSS (mise à l'échelle de Windows, zoom du navigateur, écrans
// haute densité). La fenêtre SFML a la taille du canvas en pixels réels : le rendu est net, sans
// agrandissement par le navigateur.
double pixel_ratio() {
    const double r = emscripten_get_device_pixel_ratio();
    return r > 0 ? r : 1.0;
}

Vector2u canvas_css_size() {
    double w = 0, h = 0;
    emscripten_get_element_css_size(kCanvas, &w, &h);
    const double r = pixel_ratio();
    return {static_cast<unsigned>(std::lround(w * r)), static_cast<unsigned>(std::lround(h * r))};
}

void push(const Event& e) {
    if (g_window) g_window->events.push_back(e);
}

Mouse::Button dom_button(unsigned short b) {
    switch (b) {
        case 0: return Mouse::Button::Left;
        case 1: return Mouse::Button::Middle;
        case 2: return Mouse::Button::Right;
        case 3: return Mouse::Button::Extra1;
        default: return Mouse::Button::Extra2;
    }
}

// Touches du DOM (KeyboardEvent.code) vers sf::Keyboard::Key et Scancode, pour ce qu'utilisent le
// client et ImGui.
struct KeyMap {
    Keyboard::Key key;
    Keyboard::Scancode scan;
};
const std::unordered_map<std::string, KeyMap>& keymap() {
    using K = Keyboard::Key;
    using S = Keyboard::Scancode;
    static const std::unordered_map<std::string, KeyMap> m = [] {
        std::unordered_map<std::string, KeyMap> r{
            {"Escape", {K::Escape, S::Escape}},       {"Enter", {K::Enter, S::Enter}},
            {"NumpadEnter", {K::Enter, S::NumpadEnter}}, {"Backspace", {K::Backspace, S::Backspace}},
            {"Tab", {K::Tab, S::Tab}},                {"Space", {K::Space, S::Space}},
            {"Delete", {K::Delete, S::Delete}},       {"Insert", {K::Insert, S::Insert}},
            {"Home", {K::Home, S::Home}},             {"End", {K::End, S::End}},
            {"PageUp", {K::PageUp, S::PageUp}},       {"PageDown", {K::PageDown, S::PageDown}},
            {"ArrowLeft", {K::Left, S::Left}},        {"ArrowRight", {K::Right, S::Right}},
            {"ArrowUp", {K::Up, S::Up}},              {"ArrowDown", {K::Down, S::Down}},
            {"ShiftLeft", {K::LShift, S::LShift}},    {"ShiftRight", {K::RShift, S::RShift}},
            {"ControlLeft", {K::LControl, S::LControl}}, {"ControlRight", {K::RControl, S::RControl}},
            {"AltLeft", {K::LAlt, S::LAlt}},          {"AltRight", {K::RAlt, S::RAlt}},
            {"MetaLeft", {K::LSystem, S::LSystem}},   {"MetaRight", {K::RSystem, S::RSystem}},
            {"Minus", {K::Hyphen, S::Hyphen}},        {"Equal", {K::Equal, S::Equal}},
            {"Comma", {K::Comma, S::Comma}},          {"Period", {K::Period, S::Period}},
            {"Slash", {K::Slash, S::Slash}},          {"Semicolon", {K::Semicolon, S::Semicolon}},
            {"Quote", {K::Apostrophe, S::Apostrophe}}, {"BracketLeft", {K::LBracket, S::LBracket}},
            {"BracketRight", {K::RBracket, S::RBracket}}, {"Backslash", {K::Backslash, S::Backslash}},
            {"Backquote", {K::Grave, S::Grave}},
        };
        for (int i = 0; i < 26; ++i) {
            r["Key" + std::string(1, static_cast<char>('A' + i))] = {static_cast<K>(static_cast<int>(K::A) + i),
                                                                      static_cast<S>(static_cast<int>(S::A) + i)};
        }
        for (int i = 0; i < 10; ++i) {
            r["Digit" + std::to_string(i)] = {static_cast<K>(static_cast<int>(K::Num0) + i), i == 0 ? S::Num0 : static_cast<S>(static_cast<int>(S::Num1) + i - 1)};
            r["Numpad" + std::to_string(i)] = {static_cast<K>(static_cast<int>(K::Numpad0) + i), i == 0 ? S::Numpad0 : static_cast<S>(static_cast<int>(S::Numpad1) + i - 1)};
        }
        for (int i = 0; i < 12; ++i) {
            r["F" + std::to_string(i + 1)] = {static_cast<K>(static_cast<int>(K::F1) + i), static_cast<S>(static_cast<int>(S::F1) + i)};
        }
        return r;
    }();
    return m;
}

bool on_mouse(int type, const EmscriptenMouseEvent* e, void*) {
    const double r = pixel_ratio();
    const Vector2i pos{static_cast<int>(std::lround(e->targetX * r)), static_cast<int>(std::lround(e->targetY * r))};
    if (g_window) g_window->mouse = pos;
    switch (type) {
        case EMSCRIPTEN_EVENT_MOUSEMOVE: push(Event::MouseMoved{pos}); return false;
        case EMSCRIPTEN_EVENT_MOUSEDOWN:
            g_mouse_buttons[static_cast<std::size_t>(dom_button(e->button))] = true;
            push(Event::MouseButtonPressed{dom_button(e->button), pos});
            return true;
        case EMSCRIPTEN_EVENT_MOUSEUP:
            g_mouse_buttons[static_cast<std::size_t>(dom_button(e->button))] = false;
            push(Event::MouseButtonReleased{dom_button(e->button), pos});
            return true;
        case EMSCRIPTEN_EVENT_MOUSEENTER: push(Event::MouseEntered{}); return false;
        case EMSCRIPTEN_EVENT_MOUSELEAVE: push(Event::MouseLeft{}); return false;
        default: return false;
    }
}

bool on_wheel(int, const EmscriptenWheelEvent* e, void*) {
    const double r = pixel_ratio();
    const Vector2i pos{static_cast<int>(std::lround(e->mouse.targetX * r)), static_cast<int>(std::lround(e->mouse.targetY * r))};
    // DOM : delta en pixels (≈ 100 par cran) ou en lignes (≈ 3) ; SFML : 1 par cran, vers le haut positif
    const double unit = e->deltaMode == DOM_DELTA_PIXEL ? 100.0 : e->deltaMode == DOM_DELTA_LINE ? 3.0 : 1.0;
    if (e->deltaY != 0) push(Event::MouseWheelScrolled{Mouse::Wheel::Vertical, static_cast<float>(-e->deltaY / unit), pos});
    if (e->deltaX != 0) push(Event::MouseWheelScrolled{Mouse::Wheel::Horizontal, static_cast<float>(-e->deltaX / unit), pos});
    return true;
}

bool on_key(int type, const EmscriptenKeyboardEvent* e, void*) {
    // F11 appartient au navigateur (plein écran de la page, que le jeu suit par Resized) : le client
    // ne la reçoit pas, sinon il recréerait sa fenêtre et son contexte ImGui comme en natif.
    if (std::strcmp(e->code, "F11") == 0) return false;
    const auto it = keymap().find(e->code);
    KeyMap k = it == keymap().end() ? KeyMap{Keyboard::Key::Unknown, Keyboard::Scancode::Unknown} : it->second;
    // Comme SFML en natif, Key suit la disposition du clavier (AZERTY : Ctrl+A reste Ctrl+A) et
    // Scancode la position physique : les lettres et chiffres viennent de `key`, pas de `code`.
    if (std::strlen(e->key) == 1) {
        const char c = e->key[0];
        if (c >= 'a' && c <= 'z') k.key = static_cast<Keyboard::Key>(static_cast<int>(Keyboard::Key::A) + (c - 'a'));
        else if (c >= 'A' && c <= 'Z') k.key = static_cast<Keyboard::Key>(static_cast<int>(Keyboard::Key::A) + (c - 'A'));
        else if (c >= '0' && c <= '9' && std::strncmp(e->code, "Numpad", 6) != 0)
            k.key = static_cast<Keyboard::Key>(static_cast<int>(Keyboard::Key::Num0) + (c - '0'));
    }
    if (type == EMSCRIPTEN_EVENT_KEYDOWN) {
        push(Event::KeyPressed{k.key, k.scan, e->altKey, e->ctrlKey, e->shiftKey, e->metaKey});
        // Caractère saisi (TextEntered) : une seule lettre UTF-8 dans `key`, hors raccourcis.
        // AltGr arrive comme Ctrl+Alt sous Windows : ses caractères (@ # { } [ ] | \ ~ €) passent,
        // seuls Ctrl sans Alt et Cmd sont des raccourcis.
        // Ctrl+Alt + lettre ou chiffre ASCII sans caractère AltGr (Chrome envoie alors key = « s »)
        // reste un raccourci.
        const bool ascii_alnum = std::strlen(e->key) == 1 && std::isalnum(static_cast<unsigned char>(e->key[0]));
        const bool shortcut = (e->ctrlKey && (!e->altKey || ascii_alnum)) || e->metaKey;
        if (!shortcut) {
            const auto* s = reinterpret_cast<const unsigned char*>(e->key);
            const std::size_t n = std::strlen(e->key);
            char32_t c = 0;
            if (n == 1) c = s[0];
            else if (n == 2 && (s[0] & 0xE0) == 0xC0) c = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
            else if (n == 3 && (s[0] & 0xF0) == 0xE0) c = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
            else if (n == 4 && (s[0] & 0xF8) == 0xF0)
                c = ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
            if (c) push(Event::TextEntered{c});
            else if (k.key == Keyboard::Key::Backspace) push(Event::TextEntered{U'\b'});
            else if (k.key == Keyboard::Key::Enter) push(Event::TextEntered{U'\r'});
        }
    } else {
        push(Event::KeyReleased{k.key, k.scan, e->altKey, e->ctrlKey, e->shiftKey, e->metaKey});
    }
    // Ne pas laisser le navigateur interpréter Tab, Retour arrière, F1… : le jeu les gère.
    return !(e->ctrlKey || e->metaKey) || k.key == Keyboard::Key::Unknown ? true : false;
}

bool on_focus(int type, const EmscriptenFocusEvent*, void*) {
    if (g_window) g_window->focus = type == EMSCRIPTEN_EVENT_FOCUS;
    push(type == EMSCRIPTEN_EVENT_FOCUS ? Event{Event::FocusGained{}} : Event{Event::FocusLost{}});
    return false;
}

void install_callbacks() {
    emscripten_set_mousemove_callback(kCanvas, nullptr, true, on_mouse);
    emscripten_set_mousedown_callback(kCanvas, nullptr, true, on_mouse);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, on_mouse);
    emscripten_set_mouseenter_callback(kCanvas, nullptr, true, on_mouse);
    emscripten_set_mouseleave_callback(kCanvas, nullptr, true, on_mouse);
    emscripten_set_wheel_callback(kCanvas, nullptr, true, on_wheel);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, on_key);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, on_key);
    emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, on_focus);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, on_focus);
}
}  // namespace

// --- Contexte WebGL2 unique, créé au premier besoin -----------------------------------------
namespace web {
namespace {
EMSCRIPTEN_WEBGL_CONTEXT_HANDLE g_context = 0;
}
void ensure_context(bool antialias) {
    if (g_context) return;
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.minorVersion = 0;
    attrs.alpha = false;
    attrs.depth = false;
    attrs.stencil = false;
    attrs.antialias = antialias;
    attrs.preserveDrawingBuffer = true;  // captures (canvas.toDataURL) et rendu hors boucle
    g_context = emscripten_webgl_create_context(kCanvas, &attrs);
    emscripten_webgl_make_context_current(g_context);
}
}  // namespace web

// --- GlResource : un seul contexte WebGL, rien à partager ---------------------------------------
GlResource::GlResource() = default;
void GlResource::registerUnsharedGlObject(std::shared_ptr<void>) {}
void GlResource::unregisterUnsharedGlObject(std::shared_ptr<void>) {}
GlResource::TransientContextLock::TransientContextLock() = default;
GlResource::TransientContextLock::~TransientContextLock() = default;

// --- VideoMode -------------------------------------------------------------------------------
VideoMode::VideoMode(Vector2u modeSize, unsigned int modeBitsPerPixel) : size(modeSize), bitsPerPixel(modeBitsPerPixel) {}

VideoMode VideoMode::getDesktopMode() {
    int w = 0, h = 0;
    emscripten_get_screen_size(&w, &h);
    return VideoMode({static_cast<unsigned>(w), static_cast<unsigned>(h)});
}

// --- Mouse -----------------------------------------------------------------------------------
bool Mouse::isButtonPressed(Button button) {
    const auto i = static_cast<std::size_t>(button);
    return i < 5 && g_mouse_buttons[i];
}
Vector2i Mouse::getPosition() { return g_window ? g_window->mouse : Vector2i{}; }
Vector2i Mouse::getPosition(const WindowBase&) { return getPosition(); }

// --- WindowBase ------------------------------------------------------------------------------
WindowBase::WindowBase() = default;
WindowBase::~WindowBase() { close(); }
WindowBase::WindowBase(WindowBase&&) noexcept = default;
WindowBase& WindowBase::operator=(WindowBase&&) noexcept = default;

void WindowBase::create(VideoMode mode, const String&, std::uint32_t, State) {
    if (!m_impl) m_impl = std::make_unique<priv::WindowImpl>();
    m_impl->open = true;
    g_window = m_impl.get();
    // Le canvas prend la taille demandée sauf si la page lui en impose une (CSS) : on suit la page.
    Vector2u css = canvas_css_size();
    if (css.x == 0 || css.y == 0) css = mode.size;
    emscripten_set_canvas_element_size(kCanvas, static_cast<int>(css.x), static_cast<int>(css.y));
    m_impl->size = css;
    m_size = css;
    install_callbacks();
    initialize();
}

void WindowBase::create(VideoMode mode, const String& title, State state) { create(mode, title, Style::Default, state); }

void WindowBase::create(WindowHandle) {}

void WindowBase::close() {
    if (m_impl && g_window == m_impl.get()) g_window = nullptr;
    m_impl.reset();
}

bool WindowBase::isOpen() const { return m_impl && m_impl->open; }

std::optional<Event> WindowBase::pollEvent() {
    if (!m_impl) return std::nullopt;
    // Redimensionnement de la page : le canvas suit sa taille CSS.
    const Vector2u css = canvas_css_size();
    if (css.x > 0 && css.y > 0 && css != m_impl->size) {
        emscripten_set_canvas_element_size(kCanvas, static_cast<int>(css.x), static_cast<int>(css.y));
        m_impl->size = css;
        m_impl->events.push_back(Event::Resized{css});
    }
    if (m_impl->events.empty()) return std::nullopt;
    Event e = m_impl->events.front();
    m_impl->events.pop_front();
    filterEvent(e);
    return e;
}

std::optional<Event> WindowBase::waitEvent(Time) { return pollEvent(); }

Vector2i WindowBase::getPosition() const { return {}; }
void WindowBase::setPosition(Vector2i) {}
Vector2u WindowBase::getSize() const { return m_size; }
void WindowBase::setSize(Vector2u size) {
    emscripten_set_canvas_element_size(kCanvas, static_cast<int>(size.x), static_cast<int>(size.y));
    m_size = size;
    if (m_impl) m_impl->size = size;
    onResize();
}
void WindowBase::setMinimumSize(const std::optional<Vector2u>&) {}
void WindowBase::setMaximumSize(const std::optional<Vector2u>&) {}
void WindowBase::setTitle(const String& title) {
    const std::string t = title.toAnsiString();
    EM_ASM({ document.title = UTF8ToString($0); }, t.c_str());
}
void WindowBase::setIcon(Vector2u, const std::uint8_t*) {}
void WindowBase::setVisible(bool) {}
void WindowBase::setMouseCursorVisible(bool) {}
void WindowBase::setMouseCursorGrabbed(bool) {}
void WindowBase::setKeyRepeatEnabled(bool) {}
void WindowBase::setJoystickThreshold(float) {}
void WindowBase::requestFocus() {}
bool WindowBase::hasFocus() const { return m_impl && m_impl->focus; }
WindowHandle WindowBase::getNativeHandle() const { return {}; }

void WindowBase::onCreate() {}
void WindowBase::onResize() {}

void WindowBase::filterEvent(const Event& event) {
    if (const auto* resized = event.getIf<Event::Resized>()) {
        m_size = resized->size;
        onResize();
    }
}

void WindowBase::initialize() {
    m_size = m_impl ? m_impl->size : Vector2u{};
    onCreate();
}

// --- Window : contexte WebGL2 et cadence ------------------------------------------------------
Window::Window() = default;
Window::~Window() = default;
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&&) noexcept = default;

Window::Window(VideoMode mode, const String& title, std::uint32_t style, State state, const ContextSettings& settings) {
    Window::create(mode, title, style, state, settings);
}
Window::Window(VideoMode mode, const String& title, State state, const ContextSettings& settings) {
    Window::create(mode, title, Style::Default, state, settings);
}
Window::Window(WindowHandle, const ContextSettings&) {}

void Window::create(VideoMode mode, const String& title, std::uint32_t style, State state) {
    create(mode, title, style, state, ContextSettings{});
}

void Window::create(VideoMode mode, const String& title, std::uint32_t style, State state, const ContextSettings& settings) {
    if (!m_context) {
        m_context = std::make_unique<priv::GlContext>();
        web::ensure_context(settings.antiAliasingLevel > 0);
        m_context->settings = settings;
        m_context->settings.majorVersion = 3;
        m_context->settings.minorVersion = 0;
    }
    WindowBase::create(mode, title, style, state);
}

void Window::create(VideoMode mode, const String& title, State state) { create(mode, title, Style::Default, state, ContextSettings{}); }

void Window::create(VideoMode mode, const String& title, State state, const ContextSettings& settings) {
    create(mode, title, Style::Default, state, settings);
}

void Window::create(WindowHandle) {}
void Window::create(WindowHandle, const ContextSettings&) {}

void Window::close() { WindowBase::close(); }

const ContextSettings& Window::getSettings() const {
    static const ContextSettings none;
    return m_context ? m_context->settings : none;
}

void Window::setVerticalSyncEnabled(bool) {}

void Window::setFramerateLimit(unsigned int limit) { m_frameTimeLimit = limit > 0 ? seconds(1.f / static_cast<float>(limit)) : Time::Zero; }

bool Window::setActive(bool) const { return m_context != nullptr; }

void Window::display() {
    // Rend la main au navigateur, qui affiche l'image ; respecte la limite de cadence.
    const Time spent = m_clock.restart();
    const int wait = m_frameTimeLimit > spent ? static_cast<int>((m_frameTimeLimit - spent).asMilliseconds()) : 0;
    emscripten_sleep(static_cast<unsigned>(std::max(wait, 1)));
    m_clock.restart();
}

void Window::initialize() {}

// --- RenderWindow ----------------------------------------------------------------------------
RenderWindow::RenderWindow(VideoMode mode, const String& title, std::uint32_t style, State state, const ContextSettings& settings) {
    Window::create(mode, title, style, state, settings);
}
RenderWindow::RenderWindow(VideoMode mode, const String& title, State state, const ContextSettings& settings) {
    Window::create(mode, title, Style::Default, state, settings);
}
RenderWindow::RenderWindow(WindowHandle, const ContextSettings&) {}

Vector2u RenderWindow::getSize() const { return Window::getSize(); }

void RenderWindow::setIcon(const Image&) {}

bool RenderWindow::isSrgb() const { return false; }

bool RenderWindow::setActive(bool active) {
    web::bind_framebuffer(0);
    return Window::setActive(active);
}

void RenderWindow::onCreate() { RenderTarget::initialize(); }

void RenderWindow::onResize() { setView(getView()); }

}  // namespace sf
