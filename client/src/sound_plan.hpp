// Sons du jeu (1.0.6) : catalogue, rafales de pièces et sons des événements du serveur. Logique pure,
// sans SFML ni fichier : testée par tests/sound_tests.cpp ; la lecture est dans audio.hpp.
// Directions artistiques : docs/sons.md (décisions de l'utilisateur, 13-14/12/2026).
#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace iraklia::snd {

// Catégories, chacune avec son curseur de volume (menu F1). Les toasts sont coupés par défaut.
enum class Category { interface_, notifications, game, toasts };
inline constexpr int kCategories = 4;
inline constexpr std::array<const char*, kCategories> kCategoryNames = {"Interface", "Notifications", "Jeu", "Toasts"};
inline constexpr std::array<float, kCategories> kCategoryDefaults = {0.8f, 1.f, 0.9f, 0.f};

struct SoundDef {
    std::string_view id;
    Category category;
    float volume = 1.f;        // volume de départ, relatif aux autres sons de la catégorie
    float pitch_jitter = 0.f;  // variation de hauteur aléatoire, ± (0.05 : ±5 %)
    int variants = 1;          // nombre de fichiers attendus (tirés au hasard) : <id>_1 ... <id>_n
};

// Tous les sons, par identifiant. Fichier : client/assets/sounds/<id>.wav, ou <id>_1.wav, <id>_2.wav... pour
// les variantes (ogg et flac acceptés aussi). Un son sans fichier est muet.
inline constexpr SoundDef kSounds[] = {
    // Interface
    {"ui_hover", Category::interface_, 0.35f, 0.03f},
    {"ui_click", Category::interface_, 0.7f, 0.03f},
    {"ui_refuse", Category::interface_, 0.6f},
    {"toast_open", Category::toasts, 0.5f},
    {"toast_close", Category::toasts, 0.4f},
    // Notifications
    {"turn_start", Category::notifications},
    {"turn_reminder", Category::notifications},
    {"turn_reminder_special", Category::notifications},  // 1 % des rappels : l'enregistrement de l'utilisateur
    {"player_join", Category::notifications, 0.7f},
    {"player_leave", Category::notifications, 0.7f},
    {"game_start", Category::notifications},
    {"victory", Category::notifications},
    // Or et piste
    {"coin", Category::game, 0.8f, 0.06f, 3},
    {"bid_place", Category::game, 0.8f, 0.02f},
    {"bid_outbid", Category::game, 0.8f},
    {"card", Category::game, 0.6f, 0.04f, 4},  // une carte (le remélange : une par carte)
    {"card_discard", Category::game, 0.5f, 0.04f},
    {"card_flip", Category::game, 0.7f},  // carte remplacée par Zeus
    {"undo", Category::game, 0.8f},
    // Signatures des dieux au début de leur tour
    {"god_zeus", Category::game},
    {"god_poseidon", Category::game},
    {"god_ares", Category::game},
    {"god_athena", Category::game},
    {"god_apollo", Category::game},
    // Plateau
    {"troop_recruit", Category::game},
    {"troop_march", Category::game, 0.8f},
    {"troop_battle", Category::game},
    {"fleet_recruit", Category::game},
    {"fleet_sail", Category::game, 0.8f},
    {"fleet_battle", Category::game},
    {"dice", Category::game, 0.9f, 0.03f, 2},
    {"retreat", Category::game},
    {"build", Category::game},
    {"metropolis", Category::game},
    {"priest", Category::game},
    {"philosopher", Category::game},
    {"figurines_cancel", Category::game},
    // Créatures : le cri à l'achat (creature_<id>), et quelques actions
    {"creature_griffin", Category::game},
    {"creature_kraken", Category::game},
    {"creature_minotaur", Category::game},
    {"creature_chiron", Category::game},
    {"creature_medusa", Category::game},
    {"creature_polyphemus", Category::game},
    {"creature_siren", Category::game},
    {"creature_pegasus", Category::game},
    {"creature_giant", Category::game},
    {"creature_chimera", Category::game},
    {"creature_cyclops", Category::game},
    {"creature_sphinx", Category::game},
    {"creature_sylph", Category::game},
    {"creature_harpy", Category::game},
    {"creature_fates", Category::game},
    {"creature_satyr", Category::game},
    {"creature_dryad", Category::game},
    {"kraken_eat", Category::game},
    {"minotaur_death", Category::game},
    {"polyphemus_push", Category::game},
};

inline const SoundDef* find_sound(std::string_view id) {
    for (const auto& s : kSounds)
        if (s.id == id) return &s;
    return nullptr;
}

// Un son à jouer, `at` secondes après un repère : le début de la liste, le début du son précédent (rafales)
// ou la fin du son précédent (sa durée n'est connue qu'à la lecture : « les pièces, puis la troupe »).
// `pitch` multiplie la variation aléatoire du son.
enum class From { list, prev_start, prev_end };
struct Cue {
    std::string id;
    float at = 0.f;
    From from = From::list;
    float pitch = 1.f;
};

// Instant de départ de chaque son d'une liste, depuis le début de la liste. `duration(i)` : durée du son
// choisi pour le i-ième (0 s'il n'a pas de fichier). Sert à la lecture et à caler les animations sur les sons.
template <class Duration>
std::vector<float> cue_times(const std::vector<Cue>& cues, Duration duration) {
    std::vector<float> t;
    float prev_start = 0.f, prev_end = 0.f;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const From from = i == 0 ? From::list : cues[i].from;
        const float start = cues[i].at + (from == From::prev_start ? prev_start : from == From::prev_end ? prev_end : 0.f);
        t.push_back(start);
        prev_start = start;
        prev_end = std::max(prev_end, start + duration(i));  // fin de tout ce qui précède (une rafale entière)
    }
    return t;
}

// Rafale de pièces : un tintement par pièce, au pas de `step`, resserré pour que tout tienne en `max_total`
// secondes (le dernier tintement part au plus tard à max_total - kCoinTail). Instants depuis le premier.
inline constexpr float kCoinStep = 0.11f, kCoinTail = 0.25f;
inline std::vector<float> burst_times(int n, float max_total = 2.f, float step = kCoinStep, float tail = kCoinTail) {
    std::vector<float> t;
    if (n <= 0) return t;
    const float span = std::max(0.f, max_total - tail);
    const float dt = n > 1 ? std::min(step, span / static_cast<float>(n - 1)) : 0.f;
    for (int i = 0; i < n; ++i) t.push_back(static_cast<float>(i) * dt);
    return t;
}

// `n` fois le son `id` en rafale ; la première commence `gap` après la fin de ce qui précède si `after`.
// Plus la rafale est serrée, plus elle monte un peu (accélérée, jusqu'à +8 %).
inline void append_burst(std::vector<Cue>& out, const std::string& id, int n, float max_total, float step, bool after, float gap = 0.f) {
    const auto times = burst_times(n, max_total, step);
    if (times.empty()) return;
    const float dt = times.size() > 1 ? times[1] - times[0] : step;
    const float pitch = 1.f + 0.08f * std::clamp((step - dt) / step, 0.f, 1.f);
    out.push_back({id, gap, after ? From::prev_end : From::list, pitch});
    for (std::size_t i = 1; i < times.size(); ++i) out.push_back({id, dt, From::prev_start, pitch});
}

inline void append_coins(std::vector<Cue>& out, int n, bool after = false, float gap = 0.f) {
    append_burst(out, "coin", n, 2.f, kCoinStep, after, gap);
}
// Remélange : le son d'une carte, une fois par carte, en moins d'une seconde.
inline void append_shuffle(std::vector<Cue>& out, int cards) { append_burst(out, "card", cards, 0.95f, 0.07f, false); }
// Cartes de créatures achetées au tour d'avant qui partent à la défausse : une par carte, enchaînées vite.
inline void append_discard(std::vector<Cue>& out, int cards) { append_burst(out, "card_discard", cards, 0.8f, 0.12f, false); }

// Ce qu'il faut savoir en plus de l'événement.
struct Context {
    int seat = 0;                         // notre place
    std::string creature;                 // créature dont les effets sont en cours (achat dans ce lot), sinon vide
    std::vector<int> minotaur_islands;    // îles qui portent un Minotaure (avant ce lot)
};

inline int leading_number(const std::string& s) {
    int v = 0;
    bool any = false;
    for (const char c : s) {
        if (c >= '0' && c <= '9') { v = v * 10 + (c - '0'); any = true; }
        else if (any) break;
    }
    return v;
}

// Sons d'un événement du serveur (tous les joueurs entendent tout, sauf les revenus du début de cycle : seulement
// les siens). Les pièces d'une offrande ne sonnent pas ici mais pendant l'animation de fin d'enchères.
inline std::vector<Cue> event_sounds(const nlohmann::json& ev, const Context& ctx) {
    std::vector<Cue> out;
    const std::string type = ev.value("_", "");
    const auto cost = [&] { return ev.value("cost", 0); };
    if (type == "BidPlaced") out.push_back({"bid_place"});
    else if (type == "BidDisplaced") out.push_back({"bid_outbid"});
    else if (type == "IncomeReceived") {
        if (ev.value("player", 0) == ctx.seat && ctx.creature != "fates") append_coins(out, ev.value("amount", 0));
    } else if (type == "ApolloIncome") append_coins(out, ev.value("amount", 0));
    else if (type == "Recruited") {
        const std::string unit = ev.value("unit", "");
        append_coins(out, cost());
        const char* id = unit == "troop" ? "troop_recruit" : unit == "fleet" ? "fleet_recruit" : unit == "priest" ? "priest" : "philosopher";
        out.push_back({id, 0.f, out.empty() ? From::list : From::prev_end});
    } else if (type == "Built") {
        append_coins(out, cost());
        out.push_back({"build", 0.f, out.empty() ? From::list : From::prev_end});
    } else if (type == "MetropolisCreated") out.push_back({"metropolis"});
    else if (type == "FleetsMoved") {
        if (ctx.creature != "sylph") out.push_back({"fleet_sail"});  // le Zéphyr : un seul souffle, son cri
    } else if (type == "TroopsMoved") {
        if (ctx.creature != "pegasus") out.push_back({"troop_march"});  // Pégase : son cri couvre le vol
    } else if (type == "BattleStarted") {
        const bool sea = ev.value("kind", "") == "sea";
        out.push_back({sea ? "fleet_battle" : "troop_battle"});
        if (!sea && ev.contains("where") && ev["where"].is_number() &&
            std::ranges::find(ctx.minotaur_islands, ev["where"].get<int>()) != ctx.minotaur_islands.end())
            out.push_back({"creature_minotaur", 0.15f, From::prev_start});
    } else if (type == "AssaultResolved") out.push_back({"dice"});
    else if (type == "Retreated") out.push_back({"retreat"});
    else if (type == "BattleEnded") {
        const bool land = ev.value("kind", "") != "sea";
        const bool attacker_won = ev.contains("winner") && ev["winner"].is_number();
        if (land && attacker_won && ev.contains("where") && ev["where"].is_number() &&
            std::ranges::find(ctx.minotaur_islands, ev["where"].get<int>()) != ctx.minotaur_islands.end())
            out.push_back({"minotaur_death"});
    } else if (type == "CreatureBought") {
        append_coins(out, cost());
        out.push_back({"creature_" + ev.value("creature", std::string()), 0.f, out.empty() ? From::list : From::prev_end});
    } else if (type == "CreatureEffect") {
        const std::string c = ev.value("creature", ""), detail = ev.value("detail", "");
        if (c == "griffin" || c == "fates" || c == "sphinx") append_coins(out, leading_number(detail));  // PO volés, revenus, pions revendus
        else if (c == "kraken") {
            const auto comma = detail.rfind(", ");
            const int eaten = comma == std::string::npos ? 0 : leading_number(detail.substr(comma));
            out.push_back({eaten > 0 ? "kraken_eat" : "fleet_sail"});
        } else if (c == "polyphemus" && detail.find("repoussées") != std::string::npos) out.push_back({"polyphemus_push"});
    } else if (type == "TrackReplaced") out.push_back({"card_flip"});
    else if (type == "FigurinesCancelled") out.push_back({"figurines_cancel"});
    else if (type == "GameWon") out.push_back({"victory"});
    else if (type == "TurnRewound") out.push_back({"undo"});
    return out;
}

// Signature du dieu qui commence son tour (god : "zeus", "apollo"...).
inline std::string god_signature(const std::string& god) { return god.empty() ? std::string() : "god_" + god; }

// Rappel après 20 s sans rien faire pendant son tour : une fois sur 100, l'enregistrement spécial.
inline constexpr float kReminderSeconds = 20.f;
inline std::string reminder_sound(int roll_0_99) { return roll_0_99 == 0 ? "turn_reminder_special" : "turn_reminder"; }

}  // namespace iraklia::snd
