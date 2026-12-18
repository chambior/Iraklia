// Zones survolables du rendu SFML : pastilles de joueur (infobulle : son pseudo) et icônes expliquées
// (infobulle : un texte). Le dessin les enregistre à chaque image ; main.cpp les lit pour afficher
// l'infobulle ImGui. Coordonnées en pixels de la fenêtre : à n'utiliser que pour ce qui est dessiné dans la
// vue par défaut (piste, réserve). Pas de conversion de vue : le client web réimplémente RenderTarget.
#pragma once
#include <SFML/Graphics.hpp>

#include <optional>
#include <string>
#include <vector>

namespace iraklia {

struct HoverSpot {
    sf::FloatRect box;  // zone en pixels de la fenêtre
    bool round = false; // disque inscrit dans `box`
    int player = 0;     // pastille de joueur : son numéro (0 sinon)
    std::string text;   // explication (vide pour une pastille)
};

// Pièce d'un joueur dessinée à sa couleur (piste, plateau) : main.cpp y ajoute le logo de déconnexion
// quand ce joueur n'est plus connecté.
struct PlayerMark {
    sf::Vector2f center;
    float radius = 0.f;
    int player = 0;
};

class HoverSpots {
public:
    void clear() { spots_.clear(); marks_.clear(); }
    // `tag` : sorte de pastille (« ordre » : l'ordre du tour, où un clic sur la sienne change sa couleur).
    void player_disc(const sf::RenderTarget& t, sf::Vector2f center, float radius, int player, std::string tag = {}) {
        add(t, {{center.x - radius, center.y - radius}, {2 * radius, 2 * radius}}, true, player, std::move(tag));
        mark(center, radius, player);
    }
    // Pièce à la couleur d'un joueur sans infobulle (unités du plateau, qui ont déjà la leur).
    void mark(sf::Vector2f center, float radius, int player) { marks_.push_back({center, radius, player}); }
    [[nodiscard]] const std::vector<PlayerMark>& marks() const { return marks_; }
    void explain(const sf::RenderTarget& t, sf::FloatRect box, std::string text) {
        add(t, box, false, 0, std::move(text));
    }
    // La zone dessinée en dernier est au-dessus : elle l'emporte.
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

// Zones de l'image en cours (une seule fenêtre de jeu).
inline HoverSpots& hover_spots() {
    static HoverSpots spots;
    return spots;
}

}  // namespace iraklia
