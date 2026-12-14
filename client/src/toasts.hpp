// Toasts : annonces et notifications qui glissent depuis le bord droit du plateau, s'empilent, puis
// s'effacent d'elles-mêmes (au lieu de fenêtres à fermer). Logique pure (temps, empilement,
// animation) : main.cpp les dessine avec ImGui, tests/toasts_tests.cpp les vérifie sans fenêtre.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace iraklia {

struct Toast {
    enum class Kind { info, turn, announce, error };
    Kind kind = Kind::info;
    std::string text;
    std::uint64_t id = 0;   // identifiant ImGui stable (fenêtre « ##toast<id> »)
    float age = 0.f;        // secondes écoulées depuis l'arrivée (figé pendant le survol)
    float life = 4.f;       // durée totale, entrée et sortie comprises
    float y = -1.f;         // décalage vertical affiché (suit `target` en douceur ; -1 : pas encore placé)
    float height = 0.f;     // hauteur mesurée au dessin précédent (0 : inconnue)
    int count = 1;          // même message répété : « (x2) » au lieu d'un second toast
    bool hovered = false;   // survolé : ne vieillit pas
    bool closing = false;   // fermé d'un clic : joue sa sortie même sous la souris
    // Ce que le toast raconte, illustré au survol : la carte de la créature, les îles et cases du plateau.
    std::string creature;
    std::vector<int> islands;
    std::vector<std::array<int, 2>> cells;
    float screen_x = 0.f, screen_y = 0.f;  // coin haut gauche à l'écran, mesuré au dessin précédent
    int cycle = 0;                         // cycle de jeu à l'arrivée (historique)
    bool logged = false;                   // déjà copié dans l'historique
    std::uint64_t group = 0;               // mise à jour du serveur qui l'a produit (0 : aucune)
    bool undone = false;                   // le coup qu'il raconte a été annulé (grisé dans l'historique)
};

class Toasts {
public:
    static constexpr float kEnter = 0.28f;    // glissement d'entrée
    static constexpr float kExit = 0.45f;     // fondu et glissement de sortie
    static constexpr float kGap = 8.f;        // espace entre deux toasts
    static constexpr std::size_t kMax = 5;    // au-delà, les plus anciens partent
    static constexpr std::size_t kHistory = 200;  // toasts gardés pour la fenêtre d'historique

    static float default_life(Toast::Kind kind) {
        switch (kind) {
            case Toast::Kind::error: return 9.f;
            case Toast::Kind::announce: return 8.f;
            case Toast::Kind::turn: return 6.f;
            case Toast::Kind::info: break;
        }
        return 4.f;
    }

    /// Ajoute un toast en bas de la pile ; un message identique encore affiché est relancé (« x2 »).
    /// Rend le toast affiché, pour y joindre une illustration. Chaque nouveau toast entre dans l'historique.
    Toast& push(Toast::Kind kind, const std::string& text, float life = 0.f) {
        if (life <= 0.f) life = default_life(kind);
        for (Toast& t : items_) {
            if (t.kind == kind && t.text == text && !t.closing && t.age < t.life - kExit) {
                ++t.count;
                t.age = std::min(t.age, kEnter);  // reste affiché, sans rejouer l'entrée
                t.life = life;
                return t;
            }
        }
        Toast t;
        t.kind = kind;
        t.text = text;
        t.life = life;
        t.id = next_id_++;
        t.group = current_group_;
        items_.push_back(std::move(t));
        while (items_.size() > kMax) {  // les plus anciens partent (dans l'historique s'ils n'y sont pas encore)
            if (!items_.front().logged) remember(items_.front());
            items_.erase(items_.begin());
        }
        return items_.back();
    }

    /// Garde une copie d'un toast (avec son illustration) dans l'historique, le plus récent en dernier.
    void remember(const Toast& t) {
        history_.push_back(t);
        if (history_.size() > kHistory) history_.erase(history_.begin());
    }
    const std::vector<Toast>& history() const { return history_; }

    /// Les toasts poussés jusqu'à `end_group` racontent une même mise à jour du serveur (un coup).
    /// Rend son numéro. Seules les mises à jour qui portent des événements ouvrent un groupe.
    std::uint64_t begin_group() {
        current_group_ = ++next_group_;
        groups_.push_back(current_group_);
        if (groups_.size() > kHistory) groups_.erase(groups_.begin());
        return current_group_;
    }
    void end_group() { current_group_ = 0; }

    /// Annulation du tour : les `count` coups qui précèdent le groupe en cours (le retour en arrière
    /// lui-même) sont annulés. Leurs toasts, affichés ou dans l'historique, sont marqués `undone`, et
    /// ces coups ne comptent plus pour une annulation suivante. Rend le nombre de toasts marqués.
    std::size_t mark_undone(std::size_t count) {
        std::erase(groups_, current_group_);  // le retour en arrière n'est pas un coup
        std::vector<std::uint64_t> undone;
        while (undone.size() < count && !groups_.empty()) {
            undone.push_back(groups_.back());
            groups_.pop_back();
        }
        std::vector<std::uint64_t> marked;  // identifiants (un toast affiché et sa copie d'historique : un seul)
        const auto mark = [&](Toast& t) {
            if (t.group == 0 || std::ranges::find(undone, t.group) == undone.end()) return;
            t.undone = true;
            if (std::ranges::find(marked, t.id) == marked.end()) marked.push_back(t.id);
        };
        for (Toast& t : items_) mark(t);
        for (Toast& t : history_) mark(t);
        return marked.size();
    }

    /// Fait partir un toast (clic) : il joue sa sortie au lieu de disparaître d'un coup.
    void dismiss(std::uint64_t id) {
        for (Toast& t : items_)
            if (t.id == id) {
                t.age = std::max(t.age, t.life - kExit);
                t.closing = true;
            }
    }

    /// Toasts persistants (façon Civilization 5, réglage du menu de l'historique) : une fois entrés, ils
    /// restent jusqu'à ce qu'on les ferme (clic droit : `dismiss`). Sinon, ils s'effacent d'eux-mêmes.
    void set_persistent(bool on) { persistent_ = on; }
    bool persistent() const { return persistent_; }

    /// Avance le temps : vieillit les toasts non survolés, retire les finis, rapproche chacun de sa
    /// place dans la pile (les suivants remontent en douceur quand l'un part).
    void update(float dt) {
        for (Toast& t : items_)  // à sa première image, chaque toast (et son illustration) entre dans l'historique
            if (!t.logged) { t.logged = true; remember(t); }
        for (Toast& t : items_) {
            if (t.closing) t.age += dt;
            else if (persistent_) t.age = std::max(t.age, std::min(t.age + dt, kEnter));  // entre, puis reste
            else if (!t.hovered) t.age += dt;
        }
        std::erase_if(items_, [](const Toast& t) { return t.age >= t.life; });
        float target = 0.f;
        const float k = 1.f - std::exp(-dt * 14.f);  // poursuite exponentielle, indépendante du rythme d'images
        for (Toast& t : items_) {
            if (t.y < 0.f) t.y = target;  // arrivée : directement à sa place (l'entrée glisse en x)
            else t.y += (target - t.y) * k;
            target += (t.height > 0.f ? t.height : 40.f) + kGap;
        }
    }

    const std::vector<Toast>& items() const { return items_; }
    std::vector<Toast>& items() { return items_; }
    bool empty() const { return items_.empty(); }

    /// Décalage horizontal de 0 (en place) à 1 (hors champ, à droite) : glisse à l'entrée et à la sortie.
    static float slide(const Toast& t) {
        if (t.age < kEnter) return 1.f - ease_out(t.age / kEnter);
        const float out = t.life - t.age;
        if (out < kExit) return 1.f - ease_out(std::max(out, 0.f) / kExit);
        return 0.f;
    }
    /// Opacité : pleine sauf pendant l'entrée et la sortie.
    static float alpha(const Toast& t) {
        const float in = std::clamp(t.age / kEnter, 0.f, 1.f);
        const float out = std::clamp((t.life - t.age) / kExit, 0.f, 1.f);
        return std::min(in, out);
    }
    /// Temps restant, de 1 à 0 : la barre en bas du toast.
    static float remaining(const Toast& t) { return std::clamp(1.f - t.age / t.life, 0.f, 1.f); }

    static float ease_out(float x) {  // cubique : rapide puis freinée
        x = std::clamp(x, 0.f, 1.f);
        const float u = 1.f - x;
        return 1.f - u * u * u;
    }

private:
    std::vector<Toast> items_;
    std::vector<Toast> history_;
    std::uint64_t next_id_ = 1;
    bool persistent_ = false;
    std::vector<std::uint64_t> groups_;  // mises à jour du serveur reçues, la plus récente en dernier
    std::uint64_t current_group_ = 0;
    std::uint64_t next_group_ = 0;
};

}  // namespace iraklia
