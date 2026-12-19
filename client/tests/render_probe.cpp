// Render probe: the same program is built natively (SFML) and for the browser (WebGL2
// backend, client/web). It draws into a RenderTexture a sample of what the client uses
// (shapes and outlines, repeated and smoothed textures, outlined text, rotated sprite, vertex
// array, nested RenderTexture, blend modes, zoomed view) and saves it as PNG.
// tests/compare_render.py compares the two images.
//   render_probe <output.png> <font.ttf>
#include <SFML/Graphics.hpp>

#include <cmath>
#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage : render_probe <sortie.png> <police.ttf>\n");
        return 2;
    }
    // A graphics context is needed in the browser; natively, the window is unnecessary but
    // has no effect on rendering (we draw into a RenderTexture).
    sf::RenderWindow window(sf::VideoMode({64, 64}), "probe");

    const sf::Vector2u size{480, 320};
    sf::RenderTexture rt(size);
    rt.clear(sf::Color(24, 70, 118));

    // Generated texture: checkerboard with gradient, repeated and smoothed
    sf::Image img(sf::Vector2u{16, 16}, sf::Color::Black);
    for (unsigned y = 0; y < 16; ++y)
        for (unsigned x = 0; x < 16; ++x)
            img.setPixel({x, y}, ((x / 4 + y / 4) % 2) ? sf::Color(240, 200, 60, 255) : sf::Color(30, 150, 90, static_cast<std::uint8_t>(120 + 8 * x)));
    sf::Texture tex(img);
    tex.setRepeated(true);
    tex.setSmooth(true);

    sf::RectangleShape rect({140, 70});
    rect.setPosition({20, 20});
    rect.setFillColor(sf::Color(200, 60, 60));
    rect.setOutlineColor(sf::Color::White);
    rect.setOutlineThickness(3);
    rt.draw(rect);

    sf::CircleShape circle(40, 6);  // hexagon, like the board's hexes
    circle.setOrigin({40, 40});
    circle.setPosition({240, 70});
    circle.setTexture(&tex);
    circle.setTextureRect(sf::IntRect({0, 0}, {64, 64}));
    circle.setOutlineColor(sf::Color(60, 110, 220));
    circle.setOutlineThickness(-4);
    rt.draw(circle);

    sf::ConvexShape convex(3);
    convex.setPoint(0, {340, 20});
    convex.setPoint(1, {460, 90});
    convex.setPoint(2, {330, 110});
    convex.setFillColor(sf::Color(138, 64, 200, 180));
    rt.draw(convex);

    sf::Font font(argv[2]);
    const std::string label = "Iraklia 10 +2 Éé";
    sf::Text text(font, sf::String::fromUtf8(label.begin(), label.end()), 26);
    text.setStyle(sf::Text::Bold);
    text.setFillColor(sf::Color(236, 200, 40));
    text.setOutlineColor(sf::Color(0, 0, 0, 200));
    text.setOutlineThickness(1.5f);
    text.setPosition({20, 120});
    rt.draw(text);

    sf::Sprite sprite(tex, sf::IntRect({0, 0}, {16, 16}));
    sprite.setOrigin({8, 8});
    sprite.setScale({3, 2});
    sprite.setRotation(sf::degrees(30));
    sprite.setPosition({420, 160});
    sprite.setColor(sf::Color(255, 255, 255, 200));
    rt.draw(sprite);

    sf::VertexArray strip(sf::PrimitiveType::TriangleStrip, 4);
    strip[0] = {{20, 180}, sf::Color::Red};
    strip[1] = {{20, 240}, sf::Color::Green};
    strip[2] = {{160, 180}, sf::Color::Blue};
    strip[3] = {{160, 240}, sf::Color(255, 255, 255, 60)};
    rt.draw(strip);

    // Nested RenderTexture (flipped pixels) drawn by a sprite
    sf::RenderTexture inner({100, 60});
    inner.clear(sf::Color::Transparent);
    sf::CircleShape dot(20);
    dot.setPosition({5, 5});
    dot.setFillColor(sf::Color(30, 200, 70));
    inner.draw(dot);
    sf::RectangleShape bar({40, 10});
    bar.setPosition({55, 45});
    bar.setFillColor(sf::Color::White);
    inner.draw(bar);
    inner.display();
    sf::Sprite innerSprite(inner.getTexture());
    innerSprite.setPosition({190, 170});
    rt.draw(innerSprite);

    // Blending: multiply and subtract (the client uses them for veils and masks)
    sf::RectangleShape veil({120, 50});
    veil.setPosition({300, 200});
    veil.setFillColor(sf::Color(255, 120, 120));
    rt.draw(veil, sf::BlendMultiply);
    sf::RectangleShape cut({50, 30});
    cut.setPosition({330, 210});
    cut.setFillColor(sf::Color(0, 0, 0, 255));
    rt.draw(cut, sf::BlendMode(sf::BlendMode::Factor::Zero, sf::BlendMode::Factor::OneMinusSrcAlpha));

    // Zoomed and rotated view on a sub-area of the target
    sf::View view(sf::FloatRect({0, 0}, {240, 160}));
    view.setViewport(sf::FloatRect({0.5f, 0.75f}, {0.25f, 0.25f}));
    view.setRotation(sf::degrees(10));
    rt.setView(view);
    sf::CircleShape small(50);
    small.setFillColor(sf::Color(255, 255, 255, 150));
    small.setPosition({60, 20});
    rt.draw(small);
    rt.setView(rt.getDefaultView());

    rt.display();
    if (!rt.getTexture().copyToImage().saveToFile(argv[1])) {
        std::fprintf(stderr, "échec de l'enregistrement de %s\n", argv[1]);
        return 1;
    }
    std::printf("sonde enregistrée : %s\n", argv[1]);
    return 0;
}
