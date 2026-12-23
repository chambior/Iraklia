#include "iraklia/bots/features.hpp"

#include <algorithm>
#include <bit>

#include "iraklia/assert.hpp"
#include "iraklia/cycle.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"

namespace iraklia::bots {

namespace {

class Writer {
public:
    explicit Writer(Features& out) : out_(out) { out_.fill(0.0F); }
    void put(double value) { out_[at_++] = static_cast<float>(value); }
    void flag(bool value) { put(value ? 1.0 : 0.0); }
    void one_hot(std::size_t index, std::size_t size) {
        for (std::size_t i = 0; i < size; ++i) flag(i == index);
    }
    void skip(std::size_t count) { at_ += count; }
    [[nodiscard]] std::size_t at() const { return at_; }

private:
    Features& out_;
    std::size_t at_ = 0;
};

}  // namespace

void encode(const Board& board, const State& state, PlayerId perspective, Features& out) {
    Writer w(out);
    const unsigned n = state.player_count;
    // indice relatif d'un joueur : 0 = soi, 1 = le suivant, ... ; `relative_owner` : 0 = personne
    const auto relative = [&](PlayerId player) { return static_cast<std::size_t>((player + n - perspective) % n); };
    const auto relative_owner = [&](PlayerId owner) { return owner == 0 ? std::size_t{0} : 1 + relative(owner); };
    const auto player_at = [&](std::size_t rel) { return static_cast<PlayerId>((perspective - 1U + rel) % n + 1U); };

    // --- global
    w.one_hot(n - 2U, 4);
    w.put(state.cycle / 20.0);
    w.one_hot(static_cast<std::size_t>(state.phase), 3);
    w.flag(state.battle.kind != BattleKind::none);
    for (const God god : kMainGods) {  // place du dieu sur la piste (0 : absent ou caché)
        double place = 0;
        for (std::size_t i = 0; i < state.gods_visible.size(); ++i) {
            if (state.gods_visible[i] == god) place = static_cast<double>(i + 1) / 4.0;
        }
        w.put(place);
    }
    for (const Creature creature : state.creature_track) {
        w.one_hot(creature == Creature::none ? kCreatureCount : static_cast<std::size_t>(creature), kCreatureCount + 1);
    }
    w.put(static_cast<double>(state.creature_draw.size()) / static_cast<double>(kCreatureCount));
    IRAKLIA_ASSERT(w.at() == kGlobalFeatures);

    // --- joueurs, dans l'ordre relatif
    for (std::size_t rel = 0; rel < kMaxPlayers; ++rel) {
        if (rel >= n) {
            w.skip(kPlayerFeatures);
            continue;
        }
        const PlayerId p = player_at(rel);
        const PlayerState& me = state.player(p);
        unsigned islands = 0, buildings = 0, kinds = 0, troops = 0, fleets = 0, horns = 0, biggest = 0;
        for (const IslandId island : board.island_ids) {
            if (state.troops[island].owner() == p) {
                const unsigned army = state.troops[island].count() + minotaur_units(state, island, p);
                troops += state.troops[island].count();
                biggest = std::max(biggest, army);
            }
            if (state.island_owner[island] != p) continue;
            ++islands;
            for (std::size_t slot = 0; slot < board.islands[island].size; ++slot) {
                const Building built = state.buildings[island][slot];
                if (built == Building::none) continue;
                ++buildings;
                if (built != Building::metropolis) kinds |= 1U << (static_cast<unsigned>(built) - 1U);
            }
        }
        for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
            if (state.fleets[cell].owner() != p) continue;
            fleets += state.fleets[cell].count();
            if (board.horns_at_sea[cell]) ++horns;
        }
        w.flag(true);
        w.put(me.gold / 20.0);
        w.put(income(board, state, p) / 10.0);
        w.put(islands / 10.0);
        w.put(metropolis_count(board, state, p) / 3.0);
        w.put(me.philosophers / 4.0);
        w.put(me.priests / 4.0);
        w.put(troops / 8.0);
        w.put(fleets / 8.0);
        w.put(buildings / 10.0);
        w.put(biggest / 8.0);
        w.put(horns / 6.0);
        w.put(std::popcount(kinds) / 4.0);
        for (unsigned bit = 0; bit < 4; ++bit) w.flag(((kinds >> bit) & 1U) != 0);
        // ordre des offrandes, et le dieu qu'il joue ce cycle (avec : a-t-il déjà joué ?)
        double order = 0;
        for (std::size_t i = 0; i < state.turn_order.size(); ++i) {
            if (state.turn_order[i] == p) order = static_cast<double>(i + 1) / static_cast<double>(n);
        }
        w.put(order);
        std::size_t god = kGodCount;  // aucun
        bool played = false;
        for (std::size_t i = 0; i < state.action_order.size(); ++i) {
            if (state.action_order[i].player == p) {
                god = static_cast<std::size_t>(state.action_order[i].god);
                played = i < state.action_cursor;
            }
        }
        w.flag(played);
        w.one_hot(god, kGodCount);  // kGodCount : rien (hors de la liste)
        w.put(0);  // réservé
        // sa mise en cours (offrandes)
        std::size_t bid_god = kGodCount;
        double amount = 0;
        for (std::size_t g = 0; g < kGodCount; ++g) {
            if (state.bids[g].player == p) {
                bid_god = g;
                amount = state.bids[g].amount / 20.0;
            }
        }
        for (const PlayerId apollo : state.apollo_order) {
            if (apollo == p) bid_god = static_cast<std::size_t>(God::apollo);
        }
        w.one_hot(bid_god, kGodCount);
        w.put(amount);
        w.flag(state.phase != Phase::finished && current_player(state) == p);
    }
    IRAKLIA_ASSERT(w.at() == kGlobalFeatures + kMaxPlayers * kPlayerFeatures);

    // --- îles (identifiants 1 à 15)
    for (IslandId island = 1; island < kMaxIslands; ++island) {
        const bool exists = std::find(board.island_ids.begin(), board.island_ids.end(), island) != board.island_ids.end();
        if (!exists) {
            w.skip(kIslandFeatures);
            continue;
        }
        w.one_hot(relative_owner(state.island_owner[island]), 6);
        const UnitStack troops = state.troops[island];
        w.put(troops.owner() != 0 ? (troops.owner() == state.island_owner[island] ? 1.0 : -1.0) * troops.count() / 8.0 : 0.0);
        std::array<unsigned, 5> by_type{};
        for (std::size_t slot = 0; slot < board.islands[island].size; ++slot) {
            const Building built = state.buildings[island][slot];
            if (built != Building::none) ++by_type[static_cast<std::size_t>(built) - 1U];
        }
        for (const unsigned count : by_type) w.put(count / 2.0);
        w.put((board.islands[island].horns + state.extra_prosperity[island]) / 3.0);
        bool figurine = false;
        for (const Figurine& f : state.figurines) figurine = figurine || f.island == island;
        w.flag(figurine);
    }

    // --- mers
    for (std::size_t cell = 0; cell < kMaxSea; ++cell) {
        if (cell >= board.sea.size()) {
            w.skip(kSeaFeatures);
            continue;
        }
        const UnitStack fleets = state.fleets[cell];
        w.one_hot(relative_owner(fleets.owner()), 6);
        w.put(fleets.count() / 3.0);
        w.flag(board.horns_at_sea[cell]);
    }
    IRAKLIA_ASSERT(w.at() == kFeatureCountV1);

    // --- version 2 : ce qui manquait pour juger une position de mises
    for (std::size_t creature = 0; creature < kCreatureCount; ++creature) {
        bool discarded = false;
        for (const Creature c : state.creature_discard) discarded = discarded || static_cast<std::size_t>(c) == creature;
        w.flag(discarded);
    }
    for (std::size_t rel = 0; rel < kMaxPlayers; ++rel) {
        if (rel >= n) {
            w.skip(kExtraPlayerFeatures);
            continue;
        }
        const PlayerId p = player_at(rel);
        // ses pions d'offrande : dieux tenus (avec le montant), puis Apollon. La version 1 n'en montre qu'un
        // (Apollon s'il y est, sinon le dernier dieu) : ici l'autre, s'il y en a deux (2 joueurs).
        std::array<std::pair<std::size_t, double>, 4> pawns{};
        std::size_t count = 0, shown = 0;
        for (std::size_t g = 0; g < kGodCount; ++g) {
            if (state.bids[g].player == p && count < pawns.size()) {
                shown = count;
                pawns[count++] = {g, state.bids[g].amount / 20.0};
            }
        }
        bool on_apollo = false;
        double apollo_rank = 0;
        for (std::size_t i = 0; i < state.apollo_order.size(); ++i) {
            if (state.apollo_order[i] != p) continue;
            if (!on_apollo) {
                shown = count;
                apollo_rank = static_cast<double>(i + 1) / static_cast<double>(n);
            }
            on_apollo = true;
            if (count < pawns.size()) pawns[count++] = {static_cast<std::size_t>(God::apollo), 0.0};
        }
        std::size_t second = kGodCount;
        double second_amount = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (i == shown) continue;
            second = pawns[i].first;
            second_amount = pawns[i].second;
            break;
        }
        w.one_hot(second, kGodCount);
        w.put(second_amount);
        const std::size_t discs = n == 2 ? 2 : 1;
        w.put(state.phase == Phase::offerings && count < discs ? static_cast<double>(discs - count) / 2.0 : 0.0);
        w.flag(state.phase == Phase::offerings && state.displaced.player == p);
        w.put(apollo_rank);
        // son autre dieu du cycle (2 joueurs) : la version 1 montre le dernier de la file
        std::size_t other_god = kGodCount, last_slot = state.action_order.size();
        bool other_played = false;
        for (std::size_t i = 0; i < state.action_order.size(); ++i)
            if (state.action_order[i].player == p) last_slot = i;
        for (std::size_t i = 0; i < last_slot && i < state.action_order.size(); ++i) {
            if (state.action_order[i].player != p) continue;
            other_god = static_cast<std::size_t>(state.action_order[i].god);
            other_played = i < state.action_cursor;
            break;
        }
        w.one_hot(other_god, kGodCount);
        w.flag(other_played);
        unsigned temples = 0;
        for (const IslandId island : board.island_ids) {
            if (state.island_owner[island] != p) continue;
            for (std::size_t slot = 0; slot < board.islands[island].size; ++slot)
                temples += state.buildings[island][slot] == Building::temple ? 1U : 0U;
        }
        w.put(temples / 3.0);
    }
    IRAKLIA_ASSERT(w.at() == kFeatureCountV2);

    // --- version 3 : les menaces (raid sur une Métropole mal gardée, enchère que personne ne peut suivre)
    const auto reachable = [&](Creature wanted) {
        bool on_track = false, chimera = false, discarded = false;
        for (const Creature c : state.creature_track) {
            on_track = on_track || c == wanted;
            chimera = chimera || c == Creature::chimera;
        }
        for (const Creature c : state.creature_discard) discarded = discarded || c == wanted;
        return on_track || (chimera && discarded);
    };
    w.flag(reachable(Creature::pegasus));
    w.flag(reachable(Creature::cyclops));
    // ce que chacun peut miser au plus : son or, plus un par Prêtre
    std::array<unsigned, kMaxPlayers + 1> reach{};
    unsigned all_gold = 0;
    for (PlayerId p = 1; p <= n; ++p) {
        reach[p] = state.player(p).gold + state.player(p).priests;
        all_gold += state.player(p).gold;
    }
    for (std::size_t rel = 0; rel < kMaxPlayers; ++rel) {
        if (rel >= n) {
            w.skip(kThreatPlayerFeatures);
            continue;
        }
        const PlayerId p = player_at(rel);
        unsigned weakest = 99;
        for (const IslandId island : board.island_ids) {
            if (state.island_owner[island] != p) continue;
            bool metropolis = false;
            for (std::size_t slot = 0; slot < board.islands[island].size; ++slot)
                metropolis = metropolis || state.buildings[island][slot] == Building::metropolis;
            if (!metropolis) continue;
            const unsigned guards = state.troops[island].owner() == p ? state.troops[island].count() : 0U;
            weakest = std::min(weakest, guards);
        }
        w.put(weakest == 99 ? 0.0 : std::min(weakest, 4U) / 4.0);
        w.flag(weakest <= 1);
        w.put(all_gold == 0 ? 0.0 : static_cast<double>(state.player(p).gold) / all_gold);
        unsigned rival = 0;
        for (PlayerId other = 1; other <= n; ++other)
            if (other != p) rival = std::max(rival, reach[other]);
        w.flag(reach[p] > rival);
        w.put(std::clamp((static_cast<double>(reach[p]) - rival) / 20.0, -1.0, 1.0));
    }
    IRAKLIA_ASSERT(w.at() == kFeatureCount);
}

}  // namespace iraklia::bots
