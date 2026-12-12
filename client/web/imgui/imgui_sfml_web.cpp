// Les fonctions d'imgui-sfml qu'utilise le client (imgui-SFML.h, v3.0), pour le navigateur : la
// traduction des sf::Event en entrées ImGui, et le rendu par le backend officiel d'ImGui pour
// OpenGL ES 3 / WebGL2 (backends/imgui_impl_opengl3.cpp).
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/RenderWindow.hpp>
#include <SFML/Graphics/Sprite.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <SFML/Window/Event.hpp>
#include <imgui-SFML.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <GLES3/gl3.h>
#include <emscripten.h>

#include <cstdint>
#include <optional>
#include <string>

namespace {

ImGuiKey imgui_key(sf::Keyboard::Key key) {
    using K = sf::Keyboard::Key;
    switch (key) {
        case K::Tab: return ImGuiKey_Tab;
        case K::Left: return ImGuiKey_LeftArrow;
        case K::Right: return ImGuiKey_RightArrow;
        case K::Up: return ImGuiKey_UpArrow;
        case K::Down: return ImGuiKey_DownArrow;
        case K::PageUp: return ImGuiKey_PageUp;
        case K::PageDown: return ImGuiKey_PageDown;
        case K::Home: return ImGuiKey_Home;
        case K::End: return ImGuiKey_End;
        case K::Insert: return ImGuiKey_Insert;
        case K::Delete: return ImGuiKey_Delete;
        case K::Backspace: return ImGuiKey_Backspace;
        case K::Space: return ImGuiKey_Space;
        case K::Enter: return ImGuiKey_Enter;
        case K::Escape: return ImGuiKey_Escape;
        case K::LControl: return ImGuiKey_LeftCtrl;
        case K::LShift: return ImGuiKey_LeftShift;
        case K::LAlt: return ImGuiKey_LeftAlt;
        case K::LSystem: return ImGuiKey_LeftSuper;
        case K::RControl: return ImGuiKey_RightCtrl;
        case K::RShift: return ImGuiKey_RightShift;
        case K::RAlt: return ImGuiKey_RightAlt;
        case K::RSystem: return ImGuiKey_RightSuper;
        default: break;
    }
    const int k = static_cast<int>(key);
    if (k >= static_cast<int>(K::A) && k <= static_cast<int>(K::Z)) return static_cast<ImGuiKey>(ImGuiKey_A + (k - static_cast<int>(K::A)));
    if (k >= static_cast<int>(K::Num0) && k <= static_cast<int>(K::Num9)) return static_cast<ImGuiKey>(ImGuiKey_0 + (k - static_cast<int>(K::Num0)));
    if (k >= static_cast<int>(K::F1) && k <= static_cast<int>(K::F12)) return static_cast<ImGuiKey>(ImGuiKey_F1 + (k - static_cast<int>(K::F1)));
    return ImGuiKey_None;
}

int imgui_button(sf::Mouse::Button b) {
    switch (b) {
        case sf::Mouse::Button::Left: return 0;
        case sf::Mouse::Button::Right: return 1;
        case sf::Mouse::Button::Middle: return 2;
        default: return 3;
    }
}

void modifiers(ImGuiIO& io, bool ctrl, bool shift, bool alt, bool system) {
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
    io.AddKeyEvent(ImGuiMod_Shift, shift);
    io.AddKeyEvent(ImGuiMod_Alt, alt);
    io.AddKeyEvent(ImGuiMod_Super, system);
}

bool g_backend_ready = false;

// --- Presse-papiers du navigateur (donc du système) -----------------------------------------------
// Copier : navigator.clipboard (HTTPS) ou, sinon, l'ancienne commande « copy » sur un champ caché.
// Coller : le navigateur ne laisse pas lire le presse-papiers à la demande, mais Ctrl+V déclenche un
// événement « paste » qui contient le texte : on le garde, et ImGui le lit à l'image suivante.
EM_JS_DEPS(iraklia_clipboard, "$stringToUTF8,$lengthBytesUTF8,$UTF8ToString");

EM_JS(void, web_clipboard_install, (), {
    if (window.irakliaClipboardInstalled) return;
    window.irakliaClipboardInstalled = true;
    window.irakliaPaste = '';
    window.addEventListener('paste', (e) => {
        const t = e.clipboardData ? e.clipboardData.getData('text/plain') : '';
        if (t) window.irakliaPaste = t;
    });
});

EM_JS(void, web_clipboard_copy, (const char* text), {
    const s = UTF8ToString(text);
    window.irakliaPaste = s;  // coller dans le jeu même si le navigateur refuse la copie
    const fallback = () => {
        const ta = document.createElement('textarea');
        ta.value = s;
        ta.style.position = 'fixed';
        ta.style.opacity = '0';
        document.body.appendChild(ta);
        ta.select();
        try { document.execCommand('copy'); } catch (e) {}
        document.body.removeChild(ta);
        const c = document.getElementById('canvas');
        if (c) c.focus();
    };
    if (navigator.clipboard && window.isSecureContext) navigator.clipboard.writeText(s).catch(fallback);
    else fallback();
});

EM_JS(int, web_clipboard_length, (), { return lengthBytesUTF8(window.irakliaPaste || '') + 1; });
EM_JS(void, web_clipboard_read, (char* buf, int size), { stringToUTF8(window.irakliaPaste || '', buf, size); });

std::string g_clipboard;

const char* get_clipboard(ImGuiContext*) {
    g_clipboard.assign(static_cast<std::size_t>(web_clipboard_length()), '\0');
    web_clipboard_read(g_clipboard.data(), static_cast<int>(g_clipboard.size()));
    return g_clipboard.c_str();
}

void set_clipboard(ImGuiContext*, const char* text) { web_clipboard_copy(text ? text : ""); }

void install_clipboard() {
    web_clipboard_install();
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    pio.Platform_GetClipboardTextFn = get_clipboard;
    pio.Platform_SetClipboardTextFn = set_clipboard;
}

}  // namespace

namespace ImGui::SFML {

bool Init(sf::RenderWindow& window, bool loadDefaultFont) { return Init(window, window, loadDefaultFont); }

bool Init(sf::Window& window, sf::RenderTarget& target, bool loadDefaultFont) {
    (void)window;
    if (!ImGui::GetCurrentContext()) ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "imgui_sfml_web";
    install_clipboard();
    io.DisplaySize = ImVec2(static_cast<float>(target.getSize().x), static_cast<float>(target.getSize().y));
    if (loadDefaultFont && io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
    g_backend_ready = ImGui_ImplOpenGL3_Init("#version 300 es");
    return g_backend_ready;
}

bool Init(sf::Window& window, const sf::Vector2f& displaySize, bool loadDefaultFont) {
    (void)window;
    if (!ImGui::GetCurrentContext()) ImGui::CreateContext();
    ImGui::GetIO().DisplaySize = ImVec2(displaySize.x, displaySize.y);
    install_clipboard();
    if (loadDefaultFont && ImGui::GetIO().Fonts->Fonts.empty()) ImGui::GetIO().Fonts->AddFontDefault();
    g_backend_ready = ImGui_ImplOpenGL3_Init("#version 300 es");
    return g_backend_ready;
}

void SetCurrentWindow(const sf::Window&) {}

void ProcessEvent(const sf::Window&, const sf::Event& event) {
    ImGuiIO& io = ImGui::GetIO();
    if (const auto* e = event.getIf<sf::Event::MouseMoved>()) {
        io.AddMousePosEvent(static_cast<float>(e->position.x), static_cast<float>(e->position.y));
    } else if (const auto* e = event.getIf<sf::Event::MouseButtonPressed>()) {
        io.AddMousePosEvent(static_cast<float>(e->position.x), static_cast<float>(e->position.y));
        io.AddMouseButtonEvent(imgui_button(e->button), true);
    } else if (const auto* e = event.getIf<sf::Event::MouseButtonReleased>()) {
        io.AddMousePosEvent(static_cast<float>(e->position.x), static_cast<float>(e->position.y));
        io.AddMouseButtonEvent(imgui_button(e->button), false);
    } else if (const auto* e = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (e->wheel == sf::Mouse::Wheel::Vertical) io.AddMouseWheelEvent(0.f, e->delta);
        else io.AddMouseWheelEvent(e->delta, 0.f);
    } else if (const auto* e = event.getIf<sf::Event::KeyPressed>()) {
        modifiers(io, e->control, e->shift, e->alt, e->system);
        io.AddKeyEvent(imgui_key(e->code), true);
    } else if (const auto* e = event.getIf<sf::Event::KeyReleased>()) {
        modifiers(io, e->control, e->shift, e->alt, e->system);
        io.AddKeyEvent(imgui_key(e->code), false);
    } else if (const auto* e = event.getIf<sf::Event::TextEntered>()) {
        // comme imgui-sfml : pas les caractères de contrôle ni « supprimer »
        if (e->unicode >= ' ' && e->unicode != 127) io.AddInputCharacter(e->unicode);
    } else if (event.is<sf::Event::FocusGained>()) {
        io.AddFocusEvent(true);
    } else if (event.is<sf::Event::FocusLost>()) {
        io.AddFocusEvent(false);
    } else if (event.is<sf::Event::MouseLeft>()) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
}

void Update(sf::RenderWindow& window, sf::Time dt) { Update(window, window, dt); }

void Update(sf::Window&, sf::RenderTarget& target, sf::Time dt) {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(target.getSize().x), static_cast<float>(target.getSize().y));
    io.DeltaTime = dt.asSeconds() > 0.f ? dt.asSeconds() : 1.f / 60.f;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
}

void Update(const sf::Vector2i& mousePos, const sf::Vector2f& displaySize, sf::Time dt) {
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(static_cast<float>(mousePos.x), static_cast<float>(mousePos.y));
    io.DisplaySize = ImVec2(displaySize.x, displaySize.y);
    io.DeltaTime = dt.asSeconds() > 0.f ? dt.asSeconds() : 1.f / 60.f;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
}

void Render(sf::RenderWindow& window) { Render(static_cast<sf::RenderTarget&>(window)); }

void Render(sf::RenderTarget& target) {
    (void)target.setActive(true);
    ImGui::Render();
    const ImGuiIO& io = ImGui::GetIO();
    glViewport(0, 0, static_cast<GLsizei>(io.DisplaySize.x), static_cast<GLsizei>(io.DisplaySize.y));
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void Render() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void Shutdown(const sf::Window&) { Shutdown(); }

void Shutdown() {
    if (g_backend_ready) ImGui_ImplOpenGL3_Shutdown();
    g_backend_ready = false;
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
}

bool UpdateFontTexture() {
    ImGui_ImplOpenGL3_DestroyFontsTexture();
    return ImGui_ImplOpenGL3_CreateFontsTexture();
}

std::optional<sf::Texture>& GetFontTexture() {
    static std::optional<sf::Texture> none;
    return none;
}

void SetActiveJoystickId(unsigned int) {}
void SetJoystickDPadThreshold(float) {}
void SetJoystickLStickThreshold(float) {}
void SetJoystickRStickThreshold(float) {}
void SetJoystickLTriggerThreshold(float) {}
void SetJoystickRTriggerThreshold(float) {}

}  // namespace ImGui::SFML

namespace ImGui {

namespace {
ImTextureID id_of(const sf::Texture& t) { return static_cast<ImTextureID>(static_cast<std::uintptr_t>(t.getNativeHandle())); }
ImVec4 vec4(const sf::Color& c) { return ImVec4(c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f); }
}  // namespace

void Image(const sf::Texture& texture, const sf::Color& tintColor, const sf::Color& borderColor) {
    Image(texture, sf::Vector2f(texture.getSize()), tintColor, borderColor);
}

void Image(const sf::Texture& texture, const sf::Vector2f& size, const sf::Color& tintColor, const sf::Color& borderColor) {
    ImGui::Image(id_of(texture), ImVec2(size.x, size.y), ImVec2(0, 0), ImVec2(1, 1), vec4(tintColor), vec4(borderColor));
}

void Image(const sf::RenderTexture& texture, const sf::Color& tintColor, const sf::Color& borderColor) {
    Image(texture, sf::Vector2f(texture.getSize()), tintColor, borderColor);
}

void Image(const sf::RenderTexture& texture, const sf::Vector2f& size, const sf::Color& tintColor, const sf::Color& borderColor) {
    // pixels retournés : on inverse les coordonnées verticales
    ImGui::Image(id_of(texture.getTexture()), ImVec2(size.x, size.y), ImVec2(0, 1), ImVec2(1, 0), vec4(tintColor), vec4(borderColor));
}

}  // namespace ImGui
