// Attaque de la dernière île : certificat de fin de partie (docs/derniere-ile.md §4 et §5).
//
// La preuve est prudente : chaque approximation ajoute des menaces (jamais de faux positif). Elle se
// calcule dans l'état après conquête, une fois pour toutes : Acc et Prise sont des ensembles fixes, et
// la recherche ne suit que les propriétaires des Métropoles.

#include "iraklia/last_island.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <optional>
#include <unordered_set>

#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"

namespace iraklia {

namespace {

constexpr std::array<Building, 4> kBasic{Building::port, Building::fortress, Building::temple, Building::university};
constexpr unsigned kFleetRecruits = 4;    // flottes recrutées au plus par tour de Poséidon

constexpr std::uint32_t kAllCreatures = (1U << kCreatureCount) - 1U;
constexpr std::uint32_t kFigurineCreatures = creature_bit(Creature::minotaur) | creature_bit(Creature::medusa) |
                                             creature_bit(Creature::chiron) | creature_bit(Creature::polyphemus);
// Créatures qui donnent toutes les îles à un joueur sur Arès, en version 1 (§5.3)
constexpr std::uint32_t kSeaMovers =
    creature_bit(Creature::siren) | creature_bit(Creature::sylph) | creature_bit(Creature::polyphemus);

std::uint16_t island_bit(IslandId island) { return static_cast<std::uint16_t>(1U << island); }

std::uint16_t islands_of(const Board& board, const State& state, PlayerId player) {
    std::uint16_t mask = 0;
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] == player) mask = static_cast<std::uint16_t>(mask | island_bit(island));
    }
    return mask;
}

bool has_metropolis(const State& state, IslandId island) {
    return std::ranges::find(state.buildings[island], Building::metropolis) != state.buildings[island].end();
}

bool has_all_types(const Board& board, const State& state, PlayerId player) {
    std::array<bool, 4> found{};
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] != player) continue;
        for (std::size_t kind = 0; kind < kBasic.size(); ++kind) {
            if (std::ranges::find(state.buildings[island], kBasic[kind]) != state.buildings[island].end()) found[kind] = true;
        }
    }
    return std::ranges::all_of(found, [](bool f) { return f; });
}

/// Îles de `player` sans Métropole : où la Métropole due peut être posée.
std::uint16_t free_islands(const Board& board, const State& state, PlayerId player) {
    std::uint16_t mask = 0;
    for (const IslandId island : board.island_ids) {
        if (state.island_owner[island] == player && !has_metropolis(state, island)) {
            mask = static_cast<std::uint16_t>(mask | island_bit(island));
        }
    }
    return mask;
}

unsigned units(const std::array<UnitStack, kMaxSea>& stacks, PlayerId player) {
    unsigned total = 0;
    for (const UnitStack& stack : stacks) {
        if (!stack.empty() && stack.owner() == player) total += stack.count();
    }
    return total;
}

bool has_troops(const State& state, PlayerId player) {
    return std::ranges::any_of(state.troops, [&](const UnitStack& s) { return !s.empty() && s.owner() == player; });
}

/// Fermeture d'Arès (§5.3) : les îles de `start` et toutes celles qu'on rejoint par une composante
/// connexe de `fleets` qui borde une île déjà atteinte.
std::uint16_t ares_closure(const Board& board, std::uint64_t fleets, std::uint16_t start) {
    // composantes connexes des cases de flottes, et les îles que chacune borde
    std::vector<std::uint16_t> shores;
    std::uint64_t left = fleets;
    while (left != 0) {
        std::uint64_t component = left & (~left + 1);
        std::uint64_t frontier = component;
        while (frontier != 0) {
            const auto cell = static_cast<std::size_t>(std::countr_zero(frontier));
            frontier &= frontier - 1;
            const std::uint64_t grow = board.sea_near[cell] & fleets & ~component;
            component |= grow;
            frontier |= grow;
        }
        left &= ~component;
        std::uint16_t shore = 0;
        for (std::uint64_t bits = component; bits != 0; bits &= bits - 1) {
            shore = static_cast<std::uint16_t>(shore | board.sea_islands[static_cast<std::size_t>(std::countr_zero(bits))]);
        }
        shores.push_back(shore);
    }
    std::uint16_t reached = start;
    for (bool grew = true; grew;) {
        grew = false;
        for (const std::uint16_t shore : shores) {
            if ((shore & reached) != 0 && (shore & ~reached) != 0) {
                reached = static_cast<std::uint16_t>(reached | shore);
                grew = true;
            }
        }
    }
    return reached;
}

/// Toutes les cases à au plus `steps` pas d'une case de `cells` (pas de case voisine en case voisine,
/// sans tenir compte des blocages).
std::uint64_t dilate(const Board& board, std::uint64_t cells, unsigned steps) {
    for (unsigned i = 0; i < steps; ++i) {
        std::uint64_t grown = cells;
        for (std::uint64_t bits = cells; bits != 0; bits &= bits - 1) {
            grown |= board.sea_near[static_cast<std::size_t>(std::countr_zero(bits))];
        }
        if (grown == cells) break;
        cells = grown;
    }
    return cells;
}

}  // namespace

unsigned metropolises_after_conquest(const Board& board, const State& after, PlayerId player) {
    const unsigned owned = metropolis_count(board, after, player);
    const bool due = has_all_types(board, after, player) && free_islands(board, after, player) != 0;
    return owned + (due ? 1U : 0U);
}

std::vector<RemainingTurn> remaining_threats(const Board& board, const State& after) {
    std::vector<RemainingTurn> turns;
    const std::size_t first = static_cast<std::size_t>(after.action_cursor) + 1;
    for (std::size_t i = first; i < after.action_order.size(); ++i) turns.push_back(RemainingTurn{after.action_order[i]});

    std::uint16_t all_islands = 0;
    for (const IslandId island : board.island_ids) all_islands = static_cast<std::uint16_t>(all_islands | island_bit(island));
    const auto in_play = [&](PlayerId player) { return islands_of(board, after, player) != 0; };

    std::uint32_t track = 0;
    for (const Creature creature : after.creature_track) track |= creature_bit(creature);
    const bool track_empty = track == 0;
    const bool chimera_on_track = (track & creature_bit(Creature::chimera)) != 0;
    std::uint32_t discard = 0;
    for (const Creature creature : after.creature_discard) discard |= creature_bit(creature);
    std::uint32_t board_figurines = 0;
    for (const Figurine& figurine : after.figurines) board_figurines |= creature_bit(figurine.creature);

    /// Indice, dans l'ordre complet du cycle, du tour où le moteur libère les figurines de `player` pour
    /// un tour d'indice `index` : vrai si ce tour les libère.
    const auto releases = [&](std::size_t index) {
        const PlayerId player = after.action_order[index].player;
        if (!board.rules.figurines_until_first_turn) return true;  // anciennes règles : à chacun de ses tours
        for (std::size_t j = 0; j < index; ++j) {
            if (after.action_order[j].player == player) return false;  // pas son premier tour du cycle
        }
        return true;
    };

    bool zeus_seen = false;
    std::uint32_t released = 0;  // figurines du plateau revenues dans la défausse (§5.2.1, cas 1)
    bool cancel = false;         // une figurine du plateau peut être annulée (§5.2.1, cas 2)
    for (std::size_t t = 0; t < turns.size(); ++t) {
        RemainingTurn& turn = turns[t];
        const std::size_t index = first + t;
        const PlayerId player = turn.slot.player;
        zeus_seen = zeus_seen || turn.slot.god == God::zeus;
        if (releases(index)) {
            for (const Figurine& figurine : after.figurines) {
                if (figurine.player == player) released |= creature_bit(figurine.creature);
            }
        }
        const auto access = [&] {
            if (turn.slot.god == God::apollo) return 0U;  // Apollon n'appelle pas de créature
            if (zeus_seen && !track_empty) return kAllCreatures;
            const std::uint32_t defausse = discard | released | (cancel ? board_figurines : 0U);
            return track | (chimera_on_track ? defausse : 0U);
        };
        turn.creatures = access();
        if (!cancel && !board.rules.figurines_coexist && board_figurines != 0 && (turn.creatures & kFigurineCreatures) != 0) {
            cancel = true;  // ce joueur peut annuler une figurine du plateau dès ce tour
            turn.creatures = access();
        }

        if (!in_play(player) || turn.slot.god == God::apollo) continue;  // joueur éliminé, ou Apollon : rien
        const std::uint16_t own = islands_of(board, after, player);
        const bool pegasus = (turn.creatures & creature_bit(Creature::pegasus)) != 0;
        if (pegasus && (has_troops(after, player) || turn.slot.god == God::ares)) {
            turn.takes = all_islands;
            continue;
        }
        if (turn.slot.god != God::ares) continue;
        if ((turn.creatures & kSeaMovers) != 0) {
            turn.takes = all_islands;
            continue;
        }
        // Retraites navales sous les attaques d'un Poséidon qui joue avant (§5.3.1)
        std::uint64_t fleets = fleet_mask(board, after, player);
        const unsigned ships = units(after.fleets, player);
        unsigned budget = 0;
        for (std::size_t s = 0; s < t; ++s) {
            const ActionSlot other = turns[s].slot;
            if (other.god != God::poseidon || other.player == player) continue;
            const unsigned theirs = units(after.fleets, other.player);
            if (theirs == 0 && !in_play(other.player)) continue;  // ni flotte ni île pour en recruter
            // pas de plafond à 8 : la limite vaut pour les flottes en jeu à un moment donné, et des pertes
            // en cours de tour libèrent des places pour les 4 recrues
            budget += theirs + kFleetRecruits - 1U;
        }
        if (budget != 0 && ships != 0) fleets = dilate(board, fleets, budget + ships - 1U);
        turn.takes = ares_closure(board, fleets, own);
    }
    return turns;
}

LastIslandCheck last_island_certificate(const Board& board, const State& after, PlayerId attacker) {
    const unsigned target = after.player_count == 2 ? 3U : 2U;
    LastIslandCheck check;

    // §4 : le compte de la victoire juste après la conquête
    const unsigned mine = metropolises_after_conquest(board, after, attacker);
    if (mine < target) {
        check.reason = "il faut avoir " + std::to_string(target) + " Métropoles après la conquête (tu en aurais " +
                       std::to_string(mine) + ")";
        return check;
    }

    // Les Métropoles du plateau et leurs propriétaires ; la Métropole due est posée plus bas.
    std::vector<IslandId> metros;
    for (const IslandId island : board.island_ids) {
        if (has_metropolis(after, island) && after.island_owner[island] != 0) metros.push_back(island);
    }
    const bool due = has_all_types(board, after, attacker) && free_islands(board, after, attacker) != 0;

    // §5.1 : raccourci des tiroirs
    unsigned in_play = 0;
    for (PlayerId id = 1; id <= after.player_count; ++id) in_play += islands_of(board, after, id) != 0 ? 1U : 0U;
    const auto total = static_cast<unsigned>(metros.size()) + (due ? 1U : 0U);
    if (total >= in_play * (target - 1U) + 1U) {
        check.allowed = true;
        return check;
    }

    const std::vector<RemainingTurn> turns = remaining_threats(board, after);

    // §5.4 : toutes les suites de prises de Métropoles ; une seule qui ne finit pas suffit à refuser.
    // La Métropole due : il suffit d'une pose qui garde la preuve (§7).
    std::vector<IslandId> placements;
    if (due) {
        const std::uint16_t candidates = free_islands(board, after, attacker);
        for (const IslandId island : board.island_ids) {
            if ((candidates & island_bit(island)) != 0) placements.push_back(island);
        }
    } else {
        placements.push_back(0);
    }

    std::string first_reason;
    for (const IslandId placed : placements) {
        std::vector<IslandId> islands = metros;
        if (placed != 0) islands.push_back(placed);
        std::vector<PlayerId> owners;
        for (const IslandId island : islands) owners.push_back(after.island_owner[island]);

        std::unordered_set<std::uint64_t> finished;  // états (tour, propriétaires) dont toutes les suites finissent
        std::vector<std::pair<std::size_t, IslandId>> path;  // la suite qui ne finit pas (tour, île prise)
        const auto pack = [&](std::size_t t, const std::vector<PlayerId>& who) {
            std::uint64_t key = t;
            for (const PlayerId p : who) key = key * 8U + p;
            return key;
        };
        const auto ends = [&](auto&& self, std::size_t t, std::vector<PlayerId>& who) -> bool {
            if (t == turns.size()) {
                std::array<unsigned, kMaxPlayers + 1> count{};
                for (const PlayerId p : who) ++count[p];
                for (PlayerId id = 1; id <= after.player_count; ++id) {
                    if (count[id] >= target) return true;
                }
                return false;
            }
            const std::uint64_t key = pack(t, who);
            if (finished.contains(key)) return true;
            const PlayerId taker = turns[t].slot.player;
            std::vector<std::size_t> options;
            for (std::size_t m = 0; m < islands.size(); ++m) {
                if (who[m] != taker && (turns[t].takes & island_bit(islands[m])) != 0) options.push_back(m);
            }
            const std::size_t subsets = std::size_t{1} << options.size();
            for (std::size_t subset = 0; subset < subsets; ++subset) {
                std::vector<PlayerId> next = who;
                for (std::size_t k = 0; k < options.size(); ++k) {
                    if (((subset >> k) & 1U) != 0) next[options[k]] = taker;
                }
                if (!self(self, t + 1, next)) {
                    for (std::size_t k = options.size(); k-- > 0;) {
                        if (((subset >> k) & 1U) != 0) path.insert(path.begin(), {t, islands[options[k]]});
                    }
                    return false;
                }
            }
            finished.insert(key);
            return true;
        };
        if (ends(ends, 0, owners)) {
            check.allowed = true;
            return check;
        }
        if (first_reason.empty()) {
            std::string steps;
            for (const auto& [t, island] : path) {
                if (!steps.empty()) steps += ", puis ";
                steps += "le joueur " + std::to_string(turns[t].slot.player) + " (" +
                         std::string(to_string(turns[t].slot.god)) + ") peut prendre la Métropole de l'île " +
                         std::to_string(island);
            }
            first_reason = steps.empty() ? std::string("la partie peut continuer après ce cycle")
                                         : steps + " : la partie peut continuer après ce cycle";
        }
    }
    check.reason = first_reason;
    return check;
}

State with_empty_track(const State& state) {
    State out = state;
    for (Creature& card : out.creature_track) {
        if (card != Creature::none && !out.creature_discard.contains(card)) out.creature_discard.push_back(card);
        card = Creature::none;
    }
    return out;
}

namespace {

/// La preuve tient si la piste est vidée : condition à garder après chaque achat forcé (§6.4).
bool holds_when_cleared(const Board& board, const State& state, PlayerId attacker) {
    return last_island_certificate(board, with_empty_track(state), attacker).allowed;
}

/// Joue `action` sur une copie (hasard à part) : l'état obtenu, ou rien si l'action est refusée ou ouvre un
/// combat (un achat forcé ne doit pas lancer de nouvelle attaque).
std::optional<State> try_action(const Board& board, const State& state, const Action& action) {
    State next = state;
    Pcg32Rng rng(0x1A57);
    NullSink sink;
    if (apply(board, next, action, rng, sink) != ErrorCode::ok) return std::nullopt;
    if (next.battle.kind != BattleKind::none) return std::nullopt;
    return next;
}

bool plan_from(const Board& board, const State& state, PlayerId attacker) {
    if (state.pending_metropolis == attacker) {  // la Métropole due d'abord, avec une pose qui garde la preuve
        const auto list = std::make_unique<ActionList>();
        legal_actions(board, state, *list);
        for (const Action& action : *list) {
            if (!action.is<FoundMetropolis>()) continue;
            if (const auto next = try_action(board, state, action);
                next && holds_when_cleared(board, *next, attacker) && plan_from(board, *next, attacker)) {
                return true;
            }
        }
        return false;
    }
    std::vector<std::uint8_t> slots;  // la Chimère d'abord : ensuite plus rien ne copie la défausse
    for (std::uint8_t slot = 0; slot < kTrackSlots; ++slot) {
        if (state.creature_track[slot] == Creature::chimera) slots.insert(slots.begin(), slot);
        else if (state.creature_track[slot] != Creature::none) slots.push_back(slot);
    }
    if (slots.empty()) return last_island_certificate(board, state, attacker).allowed;
    const auto list = std::make_unique<ActionList>();
    legal_actions(board, state, *list);
    for (const std::uint8_t slot : slots) {  // la carte achetée en premier ; les autres suivent
        for (const Action& action : *list) {
            if (!action.is<BuyCreature>() || action.get<BuyCreature>().slot != slot) continue;
            const auto next = try_action(board, state, action);
            if (!next || !holds_when_cleared(board, *next, attacker)) continue;
            if (plan_from(board, *next, attacker)) return true;
            break;  // le premier effet valable de cette carte ; sinon, un autre ordre
        }
    }
    return false;
}

}  // namespace

bool clear_plan_exists(const Board& board, const State& state, PlayerId attacker) {
    State start = state;
    start.pending_clear_track = 0;  // la recherche vérifie la preuve elle-même, sans les verrous du moteur
    start.last_island_attacker = 0;
    return plan_from(board, start, attacker);
}

LastIslandCheck last_island_verdict(const Board& board, const State& after, PlayerId attacker) {
    LastIslandCheck check = last_island_certificate(board, after, attacker);
    if (check.allowed) return check;
    if (std::ranges::all_of(after.creature_track, [](Creature c) { return c == Creature::none; })) return check;
    if (!holds_when_cleared(board, after, attacker)) return check;  // même la piste vide ne suffit pas
    if (!clear_plan_exists(board, after, attacker)) {
        check.reason = "impossible d'acheter les créatures restantes de la piste sans rouvrir la partie";
        return check;
    }
    check.allowed = true;
    check.clear_track = true;
    check.reason.clear();
    return check;
}

}  // namespace iraklia
