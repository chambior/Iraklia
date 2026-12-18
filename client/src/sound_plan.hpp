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
// voices (1.0.7) : citations lues à l'achat d'un prêtre ou d'un philosophe (Audio::narrate), hors catalogue.
enum class Category { interface_, notifications, game, toasts, voices };
inline constexpr int kCategories = 5;
inline constexpr std::array<const char*, kCategories> kCategoryNames = {"Interface", "Notifications", "Jeu", "Toasts", "Voix"};
inline constexpr std::array<float, kCategories> kCategoryDefaults = {0.8f, 1.f, 0.9f, 0.f, 0.5f};  // Voix à 50 % (1.0.7)

struct SoundDef {
    std::string_view id;
    Category category;
    std::string_view group;    // sous-catégorie (menu F1 › Son)
    std::string_view label;    // nom affiché
    float volume = 1.f;        // volume de départ, relatif aux autres sons de la catégorie
    float pitch_jitter = 0.f;  // variation de hauteur aléatoire, ± (0.05 : ±5 %)
    int variants = 1;          // nombre de fichiers attendus (tirés au hasard) : <id>_1 ... <id>_n
};

// Tous les sons, par identifiant. Fichier : client/assets/sounds/<id>.wav, ou <id>_1.wav, <id>_2.wav... pour
// les variantes (ogg et flac acceptés aussi). Un son sans fichier est muet.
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

// Sons coupés par défaut (réactivables dans F1 › Son) : l'utilisateur trouvait qu'il y avait trop de sons
// (14/12/2026) ; à l'achat d'un prêtre ou d'un philosophe, on n'entend que les pièces ; le pion délogé ne sert à rien.
inline constexpr std::array<std::string_view, 8> kOffByDefault = {"god_zeus", "god_poseidon", "god_ares", "god_athena",
                                                                   "god_apollo", "priest", "philosopher", "bid_outbid"};
inline bool on_by_default(std::string_view id) { return std::ranges::find(kOffByDefault, id) == kOffByDefault.end(); }
// Volume propre de départ d'un son (curseur du menu F1 › Son) : le survol des boutons, très discret, à 5 %.
inline float default_sound_volume(std::string_view id) {
    if (id == "ui_hover") return 0.05f;
    if (id == "turn_start") return 0.6f;  // « C'est à vous » : 60 % (1.0.7)
    return 1.f;
}

inline const SoundDef* find_sound(std::string_view id) {
    for (const auto& s : kSounds)
        if (s.id == id) return &s;
    return nullptr;
}

// Un son à jouer, `at` secondes après un repère : le début de la liste, le début du son précédent (rafales)
// ou la fin du son précédent (sa durée n'est connue qu'à la lecture : « les pièces, puis la troupe »).
// `pitch` multiplie la variation aléatoire du son. `reveal` : ce son montre le résultat de l'action (l'unité qui
// apparaît, les coques brisées après les dés) ; le plateau garde l'état d'avant jusqu'à son départ.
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

// Rafales (pièces, remélange ; règle de l'utilisateur, 14/12/2026) : un son tous les 100 ms jusqu'à 10 sons,
// puis un écart qui diminue linéairement jusqu'à 66 ms à 30 sons (30 sons en 2 s), et 66 ms au-delà (la
// rafale dépasse alors 2 s). Les fichiers des vrais sons ont leur pic recalé (pièces à 50 ms, cartes à 68 ms) :
// les « tacs » tombent pile au rythme.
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

// `n` fois le son `id` en rafale, au pas `dt` ; la première commence `gap` après la fin de ce qui précède si `after`.
inline void append_repeat(std::vector<Cue>& out, const std::string& id, int n, float dt, bool after, float gap = 0.f) {
    if (n <= 0) return;
    out.push_back({id, gap, after ? From::prev_end : From::list});
    for (int i = 1; i < n; ++i) out.push_back({id, dt, From::prev_start});
}

inline void append_coins(std::vector<Cue>& out, int n, bool after = false, float gap = 0.f) {
    append_repeat(out, "coin", n, burst_interval(n), after, gap);
}
// Remélange : le son d'une carte, une fois par carte (17 au plus), même règle que les pièces.
inline void append_shuffle(std::vector<Cue>& out, int cards) { append_repeat(out, "card", cards, burst_interval(cards), false); }
// Cartes de créatures achetées au tour d'avant qui partent à la défausse : une par carte, toutes les 180 ms.
inline constexpr float kDiscardStep = 0.18f;
inline void append_discard(std::vector<Cue>& out, int cards) { append_repeat(out, "card_discard", cards, kDiscardStep, false); }

// Fin des enchères : le serveur dit ce qu'a payé chaque joueur en tout (OfferingsPaid) ; à 2 joueurs, il a misé sur
// deux dieux. Répartit `paid` entre ses mises `amounts` (dans l'ordre de la piste) : chaque dieu sonne son prix,
// la réduction des Prêtres retirée sur les premiers dieux, sans descendre sous 1 PO tant qu'il reste à payer.
inline std::vector<int> split_payment(const std::vector<int>& amounts, int paid) {
    std::vector<int> out = amounts;
    int total = 0;
    for (const int a : amounts) total += a;
    int excess = std::max(0, total - std::max(paid, 0));
    for (auto& c : out) {  // d'abord sans descendre sous 1
        const int cut = std::min(excess, std::max(0, c - 1));
        c -= cut;
        excess -= cut;
    }
    for (auto& c : out) {  // payé 0 (ou moins que le nombre de dieux) : jusqu'à 0
        const int cut = std::min(excess, c);
        c -= cut;
        excess -= cut;
    }
    return out;
}

// Le Kraken glisse de sa case à la nouvelle (ou surgit de la mer) en kKrakenGlide secondes.
// Sphinx : chaque pion revendu rapporte 2 PO (core/src/engine.cpp, kSphinxPrice) ; une pièce qui tinte par PO.
inline constexpr int kSphinxPrice = 2;
// Combat : fondu d'apparition de la scène (emblèmes, dés vides) avant que les dés ne roulent.
inline constexpr float kCombatAppear = 0.3f;
inline constexpr float kKrakenGlide = 0.9f;
// Avec sa plongée et son chemin (champs `start` et `path` ajoutés par le serveur, 1.0.7) : il remonte à sa case de
// plongée en kKrakenSurface secondes, puis avance d'une case toutes les kKrakenStep secondes.
inline constexpr float kKrakenSurface = 0.5f, kKrakenStep = 0.4f;
template <class Json>
float kraken_glide(const Json& ev) {
    if (!ev.contains("start") || !ev.contains("path") || !ev["path"].is_array()) return kKrakenGlide;
    return kKrakenSurface + kKrakenStep * static_cast<float>(ev["path"].size());
}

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
        out.push_back(revealing(id, after_any(out)));
    } else if (type == "Built") {
        append_coins(out, cost());
        out.push_back(revealing("build", after_any(out)));
    } else if (type == "MetropolisCreated") out.push_back(revealing("metropolis"));
    else if (type == "FleetsMoved") {
        if (ctx.creature != "sylph") out.push_back(revealing("fleet_sail"));  // le Zéphyr : un seul souffle, son cri
    } else if (type == "TroopsMoved") {
        if (ctx.creature != "pegasus") out.push_back(revealing("troop_march"));  // Pégase : son cri couvre le vol
    } else if (type == "BattleStarted") {
        // Pas de choc ici : il suit les dés de chaque assaut. Seul le Minotaure beugle au début du combat.
        if (ev.value("kind", "") != "sea" && ev.contains("where") && ev["where"].is_number() &&
            std::ranges::find(ctx.minotaur_islands, ev["where"].get<int>()) != ctx.minotaur_islands.end())
            out.push_back({"creature_minotaur"});
        // Scène du combat : elle apparaît au premier repère (muet), en fondu de kCombatAppear ; les dés du premier
        // assaut partent au second, à la fin du fondu.
        out.push_back({"", 0.f, after_any(out)});
        out.push_back({"", kCombatAppear, From::prev_end});
    } else if (type == "AssaultResolved") {
        // Les dés, puis le choc (coques brisées, boucliers) : le résultat de l'assaut se montre avec lui.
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
        // Les pièces, puis le cri avec la carte au milieu du plateau. La Chimère n'a pas de cri : on entend la
        // créature qu'elle rejoue, quand sa carte se déchire (le client l'ajoute dès qu'il sait laquelle).
        append_coins(out, cost());
        const std::string c = ev.value("creature", std::string());
        if (c != "chimera") out.push_back(revealing("creature_" + c, after_any(out)));
    } else if (type == "CreatureEffect") {
        const std::string c = ev.value("creature", ""), detail = ev.value("detail", "");
        if (c == "griffin" || c == "fates") append_coins(out, leading_number(detail));  // PO volés, revenus
        else if (c == "sphinx") append_coins(out, kSphinxPrice * leading_number(detail));  // pions revendus, 2 PO chacun
        else if (c == "kraken") {
            const auto comma = detail.rfind(", ");
            const int eaten = comma == std::string::npos ? 0 : leading_number(detail.substr(comma));
            // Le Kraken glisse (ou surgit) sur les vagues, puis, s'il dévore des flottes, le monstre à l'arrivée.
            out.push_back({"kraken_move"});
            const float glide = kraken_glide(ev);
            if (eaten > 0) out.push_back(revealing("kraken_eat", From::prev_start, glide));
            else out.push_back({"", glide, From::prev_start, 1.f, true});  // arrivée : le plateau suit
        } else if (c == "polyphemus" && detail.find("repoussées") != std::string::npos) out.push_back(revealing("polyphemus_push"));
    } else if (type == "TrackReplaced") out.push_back(revealing("card_flip"));
    else if (type == "FigurinesCancelled") out.push_back(revealing("figurines_cancel"));
    else if (type == "GameWon") out.push_back({"victory"});
    else if (type == "TurnRewound") out.push_back({"undo"});
    return out;
}

// Carte d'une créature appelée, montrée à tous au milieu du plateau (le plateau attend la fin) : elle apparaît,
// reste, puis s'efface. La Chimère se déchire à kChimeraTear et laisse voir la créature rejouée dessous.
inline constexpr float kCardShow = 2.3f, kChimeraTear = 1.1f, kChimeraShow = 3.2f;

// Signature du dieu qui commence son tour (god : "zeus", "apollo"...).
inline std::string god_signature(const std::string& god) { return god.empty() ? std::string() : "god_" + god; }

// Rappel après 20 s sans rien faire pendant son tour : une fois sur 100, l'enregistrement spécial.
inline constexpr float kReminderSeconds = 20.f;
inline std::string reminder_sound(int roll_0_99) { return roll_0_99 == 0 ? "turn_reminder_special" : "turn_reminder"; }

}  // namespace iraklia::snd
