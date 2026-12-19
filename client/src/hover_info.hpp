// Hoverable areas of the SFML rendering: player discs (tooltip: their nickname) and explained icons
// (tooltip: a text). Drawing records them each frame; main.cpp reads them to show the ImGui
// tooltip. Coordinates in window pixels: only use for what is drawn in the default
// view (track, reserve). No view conversion: the web client reimplements RenderTarget.
#pragma once
#include <SFML/Graphics.hpp>

#include <optional>
#include <string>
#include <vector>

namespace iraklia {

struct HoverSpot {
    sf::FloatRect box;  // area in window pixels
    bool round = false; // disc inscribed in `box`
    int player = 0;     // player disc: their number (0 otherwise)
    std::string text;   // explanation (empty for a disc)
};

// A player's piece drawn in their color (track, board): main.cpp adds the disconnection logo to it
// when that player is no longer connected.
struct PlayerMark {
    sf::Vector2f center;
    float radius = 0.f;
    int player = 0;
};

class HoverSpots {
public:
    void clear() { spots_.clear(); marks_.clear(); }
    // `tag`: kind of disc ("ordre": the turn order, where clicking your own changes your color).
    void player_disc(const sf::RenderTarget& t, sf::Vector2f center, float radius, int player, std::string tag = {}) {
        add(t, {{center.x - radius, center.y - radius}, {2 * radius, 2 * radius}}, true, player, std::move(tag));
        mark(center, radius, player);
    }
    // Piece in a player's color without a tooltip (board units, which already have their own).
    void mark(sf::Vector2f center, float radius, int player) { marks_.push_back({center, radius, player}); }
    [[nodiscard]] const std::vector<PlayerMark>& marks() const { return marks_; }
    void explain(const sf::RenderTarget& t, sf::FloatRect box, std::string text) {
        add(t, box, false, 0, std::move(text));
    }
    // The area drawn last is on top: it wins.
    [[nodiscard]] std::optional<HoverSpot> at(sf::Vector2f p) const {
        for (auto it = spots_.rbegin(); it != spots_.rend(); ++it) {
            const auto& s = *it;
            if (!s.box.contains(p)) continue;
            if (s.round) {
                const sf::Vector2f c = s.box.position + s.box.size / 2.f;
                const float r = s.box.size.x / 2.f;
                if ((p.x - c.x) * (p.x - c.x) + (p.y - c.y) * (p.y - c.y) > r * r) continue;
            }
            return s;
        }
        return std::nullopt;
    }
    [[nodiscard]] std::size_t size() const { return spots_.size(); }

private:
    void add(const sf::RenderTarget& /*t*/, sf::FloatRect box, bool round, int player, std::string text) {
        spots_.push_back({box, round, player, std::move(text)});
    }
    std::vector<HoverSpot> spots_;
    std::vector<PlayerMark> marks_;
};

// Areas of the current frame (a single game window).
inline HoverSpots& hover_spots() {
    static HoverSpots spots;
    return spots;
}

}  // namespace iraklia
