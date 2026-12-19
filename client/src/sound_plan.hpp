// Game sounds (1.0.6): catalog, coin bursts and sounds for server events. Pure logic,
// no SFML or files: tested by tests/sound_tests.cpp; playback is in audio.hpp.
// Art direction: docs/sons.md (the user's decisions, 13-14/12/2026).
#pragma once

#include <nlohmann/json.hpp>

#include "i18n.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace iraklia::snd {

// Categories, each with its own volume slider (F1 menu). Toasts are muted by default.
// kCategoryNames are also the keys of the saved volumes (prefs JSON): never translate them, show
// category_label() instead.
// voices (1.0.7): quotes read aloud when a Priest or Philosopher is bought (Audio::narrate), outside the catalog.
enum class Category { interface_, notifications, game, toasts, voices };
inline constexpr int kCategories = 5;
inline constexpr std::array<const char*, kCategories> kCategoryNames = {"Interface", "Notifications", "Jeu", "Toasts", "Voix"};
inline constexpr std::array<float, kCategories> kCategoryDefaults = {0.8f, 1.f, 0.9f, 0.f, 0.5f};  // Voice at 50% (1.0.7)

struct SoundDef {
    std::string_view id;
    Category category;
    std::string_view group;    // subcategory (F1 menu › `Son`), in French: shown through group_label()
    std::string_view label;    // displayed name, in French: shown through sound_label()
    float volume = 1.f;        // initial volume, relative to the category's other sounds
    float pitch_jitter = 0.f;  // random pitch variation, ± (0.05: ±5%)
    int variants = 1;          // number of expected files (picked at random): <id>_1 ... <id>_n
};

// All sounds, by id. File: client/assets/sounds/<id>.wav, or <id>_1.wav, <id>_2.wav... for
// variants (ogg and flac accepted too). A sound with no file is silent.
inline constexpr SoundDef kSounds[] = {
    {"ui_hover", Category::interface_, "Boutons", "Survol", 0.35f, 0.03f},
    {"ui_click", Category::interface_, "Boutons", "Clic", 0.7f, 0.03f},
    {"ui_refuse", Category::interface_, "Boutons", "Refus", 0.6f},
    {"toast_open", Category::toasts, "Toasts", "Apparition", 0.5f},
    {"toast_close", Category::toasts, "Toasts", "Fermeture", 0.4f},
    {"turn_start", Category::notifications, "Tour", "C'est à vous"},
    {"turn_reminder", Category::notifications, "Tour", "Rappel après 20 s"},
    {"turn_reminder_special", Category::notifications, "Tour", "Rappel spécial (1 sur 100)"},
    {"player_join", Category::notifications, "Joueurs", "Arrivée d'un joueur", 0.7f},
    {"player_leave", Category::notifications, "Joueurs", "Départ d'un joueur", 0.7f},
    {"game_start", Category::notifications, "Partie", "Début de partie"},
    {"victory", Category::notifications, "Partie", "Victoire"},
    {"coin", Category::game, "Or et piste", "Pièce", 0.8f, 0.06f, 3},
    {"bid_place", Category::game, "Or et piste", "Pion posé sur un dieu", 0.8f, 0.02f},
    {"bid_outbid", Category::game, "Or et piste", "Pion délogé", 0.8f},
    {"undo", Category::game, "Or et piste", "Retour en arrière", 0.8f},
    {"card", Category::game, "Cartes", "Remélange (par carte)", 0.6f, 0.04f, 4},
    {"card_discard", Category::game, "Cartes", "Défausse", 0.5f, 0.04f},
    {"card_flip", Category::game, "Cartes", "Carte remplacée (Zeus)", 0.7f},
    {"god_zeus", Category::game, "Dieux", "Zeus"},
    {"god_poseidon", Category::game, "Dieux", "Poséidon"},
    {"god_ares", Category::game, "Dieux", "Arès"},
    {"god_athena", Category::game, "Dieux", "Athéna"},
    {"god_apollo", Category::game, "Dieux", "Apollon"},
    {"troop_recruit", Category::game, "Troupes", "Recrutement"},
    {"troop_march", Category::game, "Troupes", "Marche", 0.8f},
    {"troop_battle", Category::game, "Troupes", "Combat"},
    {"fleet_recruit", Category::game, "Flottes", "Recrutement"},
    {"fleet_sail", Category::game, "Flottes", "Navigation", 0.8f},
    {"fleet_battle", Category::game, "Flottes", "Combat"},
    {"dice", Category::game, "Combats", "Dés", 0.9f, 0.03f, 2},
    {"retreat", Category::game, "Combats", "Retraite"},
    {"build", Category::game, "Bâtiments et recrues", "Bâtiment"},
    {"metropolis", Category::game, "Bâtiments et recrues", "Métropole"},
    {"priest", Category::game, "Bâtiments et recrues", "Prêtre"},
    {"philosopher", Category::game, "Bâtiments et recrues", "Philosophe"},
    {"creature_griffin", Category::game, "Créatures", "Griffon"},
    {"creature_kraken", Category::game, "Créatures", "Kraken"},
    {"creature_minotaur", Category::game, "Créatures", "Minotaure"},
    {"creature_chiron", Category::game, "Créatures", "Chiron"},
    {"creature_medusa", Category::game, "Créatures", "Méduse"},
    {"creature_polyphemus", Category::game, "Créatures", "Polyphème"},
    {"creature_siren", Category::game, "Créatures", "Sirène"},
    {"creature_pegasus", Category::game, "Créatures", "Pégase"},
    {"creature_giant", Category::game, "Créatures", "Géant"},
    {"creature_chimera", Category::game, "Créatures", "Chimère"},
    {"creature_cyclops", Category::game, "Créatures", "Cyclope"},
    {"creature_sphinx", Category::game, "Créatures", "Sphinx"},
    {"creature_sylph", Category::game, "Créatures", "Zéphyr"},
    {"creature_harpy", Category::game, "Créatures", "Harpie"},
    {"creature_fates", Category::game, "Créatures", "Grées"},
    {"creature_satyr", Category::game, "Créatures", "Pan"},
    {"creature_dryad", Category::game, "Créatures", "Dryade"},
    {"kraken_move", Category::game, "Actions des créatures", "Kraken : déplacement"},
    {"kraken_eat", Category::game, "Actions des créatures", "Kraken : repas"},
    {"minotaur_death", Category::game, "Actions des créatures", "Minotaure : mort"},
    {"polyphemus_push", Category::game, "Actions des créatures", "Polyphème : flottes repoussées"},
    {"figurines_cancel", Category::game, "Actions des créatures", "Figurines qui s'annulent"},
};

// Sounds muted by default (can be re-enabled in F1 › `Son`): the user found there were too many sounds
// (14/12/2026); when buying a Priest or Philosopher, only the coins are heard; the displaced pawn sound is useless.
inline constexpr std::array<std::string_view, 8> kOffByDefault = {"god_zeus", "god_poseidon", "god_ares", "god_athena",
                                                                   "god_apollo", "priest", "philosopher", "bid_outbid"};
inline bool on_by_default(std::string_view id) { return std::ranges::find(kOffByDefault, id) == kOffByDefault.end(); }
// A sound's own initial volume (slider in F1 menu › `Son`): button hover, very discreet, at 5%.
inline float default_sound_volume(std::string_view id) {
    if (id == "ui_hover") return 0.05f;
    if (id == "turn_start") return 0.6f;  // `C'est à vous` (your turn): 60% (1.0.7)
    return 1.f;
}

inline const SoundDef* find_sound(std::string_view id) {
    for (const auto& s : kSounds)
        if (s.id == id) return &s;
    return nullptr;
}

// Displayed names, in the game language (the tables hold the French; group and label are string
// literals, so their data() is null-terminated).
inline const char* category_label(Category c) { return i18n::tr(kCategoryNames[static_cast<std::size_t>(c)]); }
inline const char* group_label(const SoundDef& d) { return i18n::tr(d.group.data()); }
inline const char* sound_label(const SoundDef& d) { return i18n::tr(d.label.data()); }

// A sound to play, `at` seconds after a reference point: the start of the list, the start of the previous sound
// (bursts) or the end of the previous sound (its duration is only known at playback: "the coins, then the troop").
// `pitch` scales the sound's random variation. `reveal`: this sound shows the action's result (the unit that
// appears, the broken hulls after the dice); the board keeps the previous state until it starts.
enum class From { list, prev_start, prev_end };
struct Cue {
    std::string id;
    float at = 0.f;
    From from = From::list;
    float pitch = 1.f;
    bool reveal = false;
};
inline Cue revealing(std::string id, From from = From::list, float at = 0.f) { return {std::move(id), at, from, 1.f, true}; }
inline From after_any(const std::vector<Cue>& out) { return out.empty() ? From::list : From::prev_end; }

// Start time of each sound in a list, from the start of the list. `duration(i)`: duration of the sound
// chosen for the i-th (0 if it has no file). Used for playback and to sync animations with sounds.
template <class Duration>
std::vector<float> cue_times(const std::vector<Cue>& cues, Duration duration) {
    std::vector<float> t;
    float prev_start = 0.f, prev_end = 0.f;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const From from = i == 0 ? From::list : cues[i].from;
        const float start = cues[i].at + (from == From::prev_start ? prev_start : from == From::prev_end ? prev_end : 0.f);
        t.push_back(start);
        prev_start = start;
        prev_end = std::max(prev_end, start + duration(i));  // end of everything before (a whole burst)
    }
    return t;
}

// Bursts (coins, reshuffle; the user's rule, 14/12/2026): one sound every 100 ms up to 10 sounds,
// then a gap shrinking linearly to 66 ms at 30 sounds (30 sounds in 2 s), and 66 ms beyond (the
// burst then exceeds 2 s). The real sound files have their peak realigned (coins at 50 ms, cards at 68 ms):
// the "clicks" land right on the beat.
inline float burst_interval(int n) {
    if (n <= 10) return 0.1f;
    if (n >= 30) return 0.066f;
    return 0.1f - (0.1f - 0.066f) * static_cast<float>(n - 10) / 20.f;
}
inline std::vector<float> burst_times(int n) {
    std::vector<float> t;
    const float dt = burst_interval(n);
    for (int i = 0; i < n; ++i) t.push_back(static_cast<float>(i) * dt);
    return t;
}

// Sound `id` `n` times in a burst, every `dt`; the first starts `gap` after the end of what precedes if `after`.
inline void append_repeat(std::vector<Cue>& out, const std::string& id, int n, float dt, bool after, float gap = 0.f) {
    if (n <= 0) return;
    out.push_back({id, gap, after ? From::prev_end : From::list});
    for (int i = 1; i < n; ++i) out.push_back({id, dt, From::prev_start});
}

inline void append_coins(std::vector<Cue>& out, int n, bool after = false, float gap = 0.f) {
    append_repeat(out, "coin", n, burst_interval(n), after, gap);
}
// Reshuffle: a card sound, once per card (17 at most), same rule as coins.
inline void append_shuffle(std::vector<Cue>& out, int cards) { append_repeat(out, "card", cards, burst_interval(cards), false); }
// Creature cards bought the previous turn going to the discard pile: one per card, every 180 ms.
inline constexpr float kDiscardStep = 0.18f;
inline void append_discard(std::vector<Cue>& out, int cards) { append_repeat(out, "card_discard", cards, kDiscardStep, false); }

// End of bidding: the server says what each player paid in total (OfferingsPaid); at 2 players, they bid on
// two gods. Splits `paid` across their bids `amounts` (in track order): each god sounds its price,
// the Priest discount taken off the first gods, without going below 1 gold while there is still something to pay.
inline std::vector<int> split_payment(const std::vector<int>& amounts, int paid) {
    std::vector<int> out = amounts;
    int total = 0;
    for (const int a : amounts) total += a;
    int excess = std::max(0, total - std::max(paid, 0));
    for (auto& c : out) {  // first without going below 1
        const int cut = std::min(excess, std::max(0, c - 1));
        c -= cut;
        excess -= cut;
    }
    for (auto& c : out) {  // paid 0 (or less than the number of gods): down to 0
        const int cut = std::min(excess, c);
        c -= cut;
        excess -= cut;
    }
    return out;
}

// The Kraken glides from its hex to the new one (or rises from the sea) in kKrakenGlide seconds.
// Sphinx: each pawn sold back yields 2 gold (core/src/engine.cpp, kSphinxPrice); one coin clink per gold.
inline constexpr int kSphinxPrice = 2;
// Battle: fade-in of the scene (emblems, blank dice) before the dice roll.
inline constexpr float kCombatAppear = 0.3f;
inline constexpr float kKrakenGlide = 0.9f;
// With its dive and its path (fields `start` and `path` added by the server, 1.0.7): it surfaces at its dive
// hex in kKrakenSurface seconds, then moves one hex every kKrakenStep seconds.
inline constexpr float kKrakenSurface = 0.5f, kKrakenStep = 0.4f;
template <class Json>
float kraken_glide(const Json& ev) {
    if (!ev.contains("start") || !ev.contains("path") || !ev["path"].is_array()) return kKrakenGlide;
    return kKrakenSurface + kKrakenStep * static_cast<float>(ev["path"].size());
}

// What must be known besides the event.
struct Context {
    int seat = 0;                         // our seat
    std::string creature;                 // creature whose effects are in progress (bought in this batch), else empty
    std::vector<int> minotaur_islands;    // islands carrying a Minotaur (before this batch)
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

// Sounds for a server event (every player hears everything, except start-of-round income: only
// their own). An offering's coins do not sound here but during the end-of-bidding animation.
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
        out.push_back(revealing(id, after_any(out)));
    } else if (type == "Built") {
        append_coins(out, cost());
        out.push_back(revealing("build", after_any(out)));
    } else if (type == "MetropolisCreated") out.push_back(revealing("metropolis"));
    else if (type == "FleetsMoved") {
        if (ctx.creature != "sylph") out.push_back(revealing("fleet_sail"));  // the Zephyr: a single gust, its cry
    } else if (type == "TroopsMoved") {
        if (ctx.creature != "pegasus") out.push_back(revealing("troop_march"));  // Pegasus: its cry covers the flight
    } else if (type == "BattleStarted") {
        // No clash here: it follows each assault's dice. Only the Minotaur bellows at the start of the battle.
        if (ev.value("kind", "") != "sea" && ev.contains("where") && ev["where"].is_number() &&
            std::ranges::find(ctx.minotaur_islands, ev["where"].get<int>()) != ctx.minotaur_islands.end())
            out.push_back({"creature_minotaur"});
        // Battle scene: it appears at the first reference point (silent), fading in over kCombatAppear; the first
        // assault's dice start at the second, at the end of the fade.
        out.push_back({"", 0.f, after_any(out)});
        out.push_back({"", kCombatAppear, From::prev_end});
    } else if (type == "AssaultResolved") {
        // The dice, then the clash (broken hulls, shields): the assault's result shows with it.
        out.push_back({"dice"});
        out.push_back(revealing(ev.value("kind", "") == "sea" ? "fleet_battle" : "troop_battle", From::prev_end));
    } else if (type == "Retreated") out.push_back(revealing("retreat"));
    else if (type == "BattleEnded") {
        const bool land = ev.value("kind", "") != "sea";
        const bool attacker_won = ev.contains("winner") && ev["winner"].is_number();
        if (land && attacker_won && ev.contains("where") && ev["where"].is_number() &&
            std::ranges::find(ctx.minotaur_islands, ev["where"].get<int>()) != ctx.minotaur_islands.end())
            out.push_back(revealing("minotaur_death"));
    } else if (type == "CreatureBought") {
        // The coins, then the cry with the card in the middle of the board. The Chimera has no cry: we hear the
        // creature it replays, when its card tears (the client adds it as soon as it knows which).
        append_coins(out, cost());
        const std::string c = ev.value("creature", std::string());
        if (c != "chimera") out.push_back(revealing("creature_" + c, after_any(out)));
    } else if (type == "CreatureEffect") {
        const std::string c = ev.value("creature", ""), detail = ev.value("detail", "");
        if (c == "griffin" || c == "fates") append_coins(out, leading_number(detail));  // gold stolen, income
        else if (c == "sphinx") append_coins(out, kSphinxPrice * leading_number(detail));  // pawns sold back, 2 gold each
        else if (c == "kraken") {
            const auto comma = detail.rfind(", ");
            const int eaten = comma == std::string::npos ? 0 : leading_number(detail.substr(comma));
            // The Kraken glides (or rises) over the waves, then, if it devours fleets, the monster on arrival.
            out.push_back({"kraken_move"});
            const float glide = kraken_glide(ev);
            if (eaten > 0) out.push_back(revealing("kraken_eat", From::prev_start, glide));
            else out.push_back({"", glide, From::prev_start, 1.f, true});  // arrival: the board follows
        } else if (c == "polyphemus" && detail.find("repoussées") != std::string::npos) out.push_back(revealing("polyphemus_push"));
    } else if (type == "TrackReplaced") out.push_back(revealing("card_flip"));
    else if (type == "FigurinesCancelled") out.push_back(revealing("figurines_cancel"));
    else if (type == "GameWon") out.push_back({"victory"});
    else if (type == "TurnRewound") out.push_back({"undo"});
    return out;
}

// Card of a summoned creature, shown to everyone in the middle of the board (the board waits for the end): it appears,
// stays, then fades. The Chimera tears at kChimeraTear and reveals the replayed creature underneath.
inline constexpr float kCardShow = 2.3f, kChimeraTear = 1.1f, kChimeraShow = 3.2f;

// Signature sound of the god starting its turn (god: "zeus", "apollo"...).
inline std::string god_signature(const std::string& god) { return god.empty() ? std::string() : "god_" + god; }

// Reminder after 20 s idle during one's turn: one time in 100, the special recording.
inline constexpr float kReminderSeconds = 20.f;
inline std::string reminder_sound(int roll_0_99) { return roll_0_99 == 0 ? "turn_reminder_special" : "turn_reminder"; }

}  // namespace iraklia::snd
