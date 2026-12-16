// Citations (1.0.6) : à l'achat d'un prêtre ou d'un philosophe, un toast montre une citation et sa source
// (texte seul, pas de voix). Prêtres : Homère et Hésiode ; philosophes : philosophes grecs ; traductions du
// domaine public, recopiées de Wikisource (client/assets/quotes.json, sources et liens dans le fichier).
// Logique pure, testée par tests/quotes_tests.cpp.
#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace iraklia {

struct Quote {
    std::string text;
    std::string source;  // « Homère, Iliade, chant I, trad. Leconte de Lisle »
    std::string voice;   // fichier de la citation lue (1.0.7), dans sounds/citations ; vide : texte seul
};

// Les citations par sorte de pion (« priest », « philosopher »), tirées sans répétition : chacune une fois avant
// qu'une autre ne revienne. Une partie neuve repart de zéro (reset).
class QuoteDeck {
public:
    void load(const nlohmann::json& j) {
        book_.clear();
        for (const char* kind : {"priest", "philosopher", "virtue"}) {
            if (!j.contains(kind) || !j[kind].is_array()) continue;
            for (const auto& q : j[kind])
                if (q.is_object() && q.contains("text")) book_[kind].push_back({q.value("text", ""), q.value("source", ""), q.value("voice", "")});
        }
        reset();
    }
    void reset() { drawn_.clear(); }
    bool empty(const std::string& kind) const { return !book_.contains(kind) || book_.at(kind).empty(); }
    std::size_t size(const std::string& kind) const { return empty(kind) ? 0 : book_.at(kind).size(); }

    template <class Rng>
    const Quote* draw(const std::string& kind, Rng& rng) {
        if (empty(kind)) return nullptr;
        const auto& all = book_.at(kind);
        auto& used = drawn_[kind];
        if (used.size() >= all.size()) used.clear();  // tout est passé : on recommence
        std::vector<std::size_t> left;
        for (std::size_t i = 0; i < all.size(); ++i)
            if (std::ranges::find(used, i) == used.end()) left.push_back(i);
        // rng() % n plutôt qu'une distribution de la bibliothèque standard, qui diffère d'une plateforme à l'autre :
        // le même tirage partout (captures comparables entre le natif et le navigateur).
        const std::size_t pick = left[static_cast<std::size_t>(rng() % left.size())];
        used.push_back(pick);
        return &all[pick];
    }

private:
    std::map<std::string, std::vector<Quote>> book_;
    std::map<std::string, std::vector<std::size_t>> drawn_;
};

// La citation entre guillemets sous `head`, puis sa source.
inline std::string quote_text(const std::string& head, const Quote& q) {
    // Extrait d'une phrase plus longue (commence par une minuscule) : « … » devant, le texte reste tel quel ; sans
    // ponctuation finale, « … » derrière aussi.
    const bool cut_start = !q.text.empty() && q.text[0] >= 'a' && q.text[0] <= 'z';
    const char last = q.text.empty() ? '.' : q.text.back();
    const bool cut_end = cut_start && last != '.' && last != '!' && last != '?';
    std::string out = head + "\n« " + (cut_start ? "… " : "") + q.text + (cut_end ? " …" : "") + " »";
    if (!q.source.empty()) out += "\n— " + q.source;
    return out;
}

// Texte du toast : « Vous avez obtenu un prêtre. », la citation entre guillemets, puis sa source.
inline std::string quote_toast(const std::string& kind, int count, const Quote& q) {
    const bool priest = kind == "priest";
    return quote_text(count > 1 ? "Vous avez obtenu " + std::to_string(count) + (priest ? " prêtres." : " philosophes.")
                                : std::string(priest ? "Vous avez obtenu un prêtre." : "Vous avez obtenu un philosophe."),
                      q);
}

// Code Konami (1.0.7) : haut haut bas bas gauche droite gauche droite B A, donné touche par touche
// ('U', 'D', 'L', 'R', 'B', 'A' ; toute autre touche : 0). Vrai à la dernière touche de la suite ; le client
// montre alors une citation « virtue » (la triche et la vertu).
class KonamiCode {
public:
    bool feed(char k) {
        static constexpr std::string_view kSeq = "UUDDLRLRBA";
        if (k == kSeq[pos_]) ++pos_;
        else pos_ = k == 'U' ? (pos_ == 2 ? 2 : 1) : 0;  // « haut haut haut » : les deux derniers comptent encore
        if (pos_ < kSeq.size()) return false;
        pos_ = 0;
        return true;
    }

private:
    std::size_t pos_ = 0;
};

}  // namespace iraklia
