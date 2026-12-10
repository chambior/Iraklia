#include "iraklia/json_io.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <string>
#include <unordered_map>

#include <nlohmann/json.hpp>

namespace iraklia {

using nlohmann::json;

// --- cartes --------------------------------------------------------------------------------

std::expected<Board, std::string> board_from_json(const json& data) {
    try {
        if (data.at("version").get<int>() != 1) {
            return std::unexpected("version de carte non supportée");
        }
        Board board;
        const int players = data.at("players").get<int>();
        if (players < 2 || players > static_cast<int>(kMaxPlayers)) {
            return std::unexpected("nombre de joueurs non supporté : " + std::to_string(players));
        }
        board.players = static_cast<std::uint8_t>(players);

        std::set<Hex> seen;
        std::vector<Hex> horns;
        std::vector<std::pair<Hex, IslandId>> land;
        for (const json& tile : data.at("tiles")) {
            const Hex pos{tile.at("x").get<std::int16_t>(), tile.at("y").get<std::int16_t>()};
            if (!seen.insert(pos).second) return std::unexpected("case dupliquée");
            const std::string kind = tile.at("kind").get<std::string>();
            if (kind == "sea") {
                board.sea.push_back(pos);
                if (tile.value("horn", false)) horns.push_back(pos);
            } else if (kind == "land") {
                land.emplace_back(pos, tile.at("island").get<IslandId>());
            } else {
                return std::unexpected("type de case inconnu : " + kind);
            }
        }
        if (board.sea.size() > kMaxSea) return std::unexpected("trop de cases de mer");
        std::ranges::sort(board.sea);
        for (const Hex& pos : horns) board.horns_at_sea.set(*board.sea_index(pos));
        std::ranges::sort(land);
        board.land = land;

        for (const json& entry : data.at("islands")) {
            const auto id = entry.at("id").get<int>();
            if (id < 1 || id >= static_cast<int>(kMaxIslands)) return std::unexpected("identifiant d'île invalide");
            Island& island = board.islands[static_cast<std::size_t>(id)];
            island.id = static_cast<IslandId>(id);
            island.horns = entry.at("horns").get<std::uint8_t>();
            island.owner = entry.at("owner").get<PlayerId>();
            const json& tiles = entry.at("tiles");
            if (tiles.size() > kMaxSlots) return std::unexpected("île trop grande");
            for (const json& tile : tiles) {
                island.tiles[island.size++] = Hex{tile.at(0).get<std::int16_t>(), tile.at(1).get<std::int16_t>()};
            }
            board.island_ids.push_back(island.id);
        }
        std::ranges::sort(board.island_ids);
        for (const auto& [pos, id] : board.land) {
            const Island& island = board.islands[id];
            const bool listed = id < kMaxIslands && island.id == id &&
                                std::find(island.tiles.begin(), island.tiles.begin() + island.size, pos) !=
                                    island.tiles.begin() + island.size;
            if (!listed) return std::unexpected("case de terre non reliée à son île");
        }

        for (const json& fleet : data.at("fleets")) {
            const auto cell = board.sea_index(Hex{fleet.at("x").get<std::int16_t>(), fleet.at("y").get<std::int16_t>()});
            if (!cell) return std::unexpected("flotte hors de la mer");
            board.fleets.emplace_back(fleet.at("player").get<PlayerId>(), *cell);
        }
        for (const json& army : data.at("armies")) {
            const auto island = army.at("island").get<int>();
            if (island < 1 || island >= static_cast<int>(kMaxIslands) || board.islands[static_cast<std::size_t>(island)].id == 0) {
                return std::unexpected("armée sur une île inconnue");
            }
            board.armies.emplace_back(army.at("player").get<PlayerId>(), static_cast<IslandId>(island));
        }
        return board;
    } catch (const json::exception& error) {
        return std::unexpected(std::string("carte mal formée : ") + error.what());
    }
}

std::expected<Board, std::string> load_board(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) return std::unexpected("carte introuvable : " + file.string());
    const json data = json::parse(in, nullptr, /*allow_exceptions=*/false);
    if (data.is_discarded()) return std::unexpected("carte illisible : " + file.string());
    return board_from_json(data);
}

// --- actions -------------------------------------------------------------------------------

std::expected<Action, std::string> action_from_json(const json& data) {
    try {
        const std::string name = data.at("_").get<std::string>();
        if (name == "PlaceBid") {
            const auto god = god_from_string(data.at("god").get<std::string>());
            if (!god) return std::unexpected("dieu inconnu");
            return Action::make(PlaceBid{data.at("player").get<PlayerId>(), *god,
                                         data.value("amount", std::uint8_t{0})});
        }
        return std::unexpected("action non gérée : " + name);
    } catch (const json::exception& error) {
        return std::unexpected(std::string("action mal formée : ") + error.what());
    }
}

// --- événements ----------------------------------------------------------------------------

namespace {

json name_or_null(Creature creature) {
    return creature == Creature::none ? json(nullptr) : json(std::string(to_string(creature)));
}

template <class Vec>
json players_list(const Vec& list) {
    json out = json::array();
    for (const auto player : list) out.push_back(static_cast<int>(player));
    return out;
}

json gods_list(const SmallVec<God, 4>& gods) {
    json out = json::array();
    for (const God god : gods) out.push_back(std::string(to_string(god)));
    return out;
}

}  // namespace

json event_to_json(const Event& event) {
    switch (event.kind()) {
        case EventKind::cycle_started: {
            const auto e = event.get<CycleStarted>();
            json creatures = json::array();
            for (const Creature c : e.creatures) creatures.push_back(name_or_null(c));
            return {{"_", "CycleStarted"}, {"cycle", e.cycle}, {"turn_order", players_list(e.turn_order)},
                    {"gods", gods_list(e.gods)}, {"creatures", creatures}};
        }
        case EventKind::income_received: {
            const auto e = event.get<IncomeReceived>();
            return {{"_", "IncomeReceived"}, {"player", e.player}, {"amount", e.amount}};
        }
        case EventKind::bid_placed: {
            const auto e = event.get<BidPlaced>();
            return {{"_", "BidPlaced"}, {"player", e.player}, {"god", std::string(to_string(e.god))},
                    {"amount", e.amount}};
        }
        case EventKind::bid_displaced: {
            const auto e = event.get<BidDisplaced>();
            return {{"_", "BidDisplaced"}, {"player", e.player}, {"god", std::string(to_string(e.god))}};
        }
        case EventKind::offerings_paid: {
            const auto e = event.get<OfferingsPaid>();
            json payments = json::array();
            for (const Payment& p : e.payments) payments.push_back(json::array({p.player, p.cost}));
            return {{"_", "OfferingsPaid"}, {"payments", payments}};
        }
        case EventKind::actions_started: {
            const auto e = event.get<ActionsStarted>();
            json order = json::array();
            for (const ActionSlot& slot : e.order) {
                order.push_back(json::array({slot.player, std::string(to_string(slot.god))}));
            }
            return {{"_", "ActionsStarted"}, {"order", order}};
        }
    }
    return nullptr;
}

// --- instantané ----------------------------------------------------------------------------

json snapshot(const Board& board, const State& state) {
    json out;
    out["cycle"] = state.cycle;
    out["phase"] = std::string(to_string(state.phase));

    json players = json::array();
    for (std::size_t i = 0; i < state.player_count; ++i) {
        const PlayerState& p = state.players[i];
        players.push_back(json::array({p.gold, p.priests, p.philosophers}));
    }
    out["players"] = players;

    json owners = json::array(), buildings = json::array(), prosperity = json::array(),
         troops = json::array();
    for (const IslandId id : board.island_ids) {
        owners.push_back(json::array({id, state.island_owner[id]}));
        json slots = json::array();
        for (std::size_t s = 0; s < board.islands[id].size; ++s) {
            const Building b = state.buildings[id][s];
            slots.push_back(b == Building::none ? json(nullptr) : json(std::string(to_string(b))));
        }
        buildings.push_back(json::array({id, slots}));
        if (state.extra_prosperity[id] > 0) prosperity.push_back(json::array({id, state.extra_prosperity[id]}));
        if (!state.troops[id].empty()) {
            troops.push_back(json::array({id, state.troops[id].owner(), state.troops[id].count()}));
        }
    }
    out["island_owner"] = owners;
    out["buildings"] = buildings;
    out["extra_prosperity"] = prosperity;
    out["troops"] = troops;

    json fleets = json::array();
    for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
        const UnitStack stack = state.fleets[cell];
        if (stack.empty()) continue;
        fleets.push_back(json::array({board.sea[cell].x, board.sea[cell].y, stack.owner(), stack.count()}));
    }
    out["fleets"] = fleets;

    out["turn_order"] = players_list(state.turn_order);
    json track = json::array(), draw = json::array(), discard = json::array();
    for (const Creature c : state.creature_track) track.push_back(name_or_null(c));
    for (const Creature c : state.creature_draw) draw.push_back(name_or_null(c));
    for (const Creature c : state.creature_discard) discard.push_back(name_or_null(c));
    out["creature_track"] = track;
    out["creature_draw"] = draw;
    out["creature_discard"] = discard;
    out["gods_visible"] = gods_list(state.gods_visible);
    out["gods_hidden"] = gods_list(state.gods_hidden);

    std::vector<std::pair<std::string, json>> bids;  // triées par nom de dieu
    for (std::size_t g = 1; g < kGodCount; ++g) {
        const Bid& bid = state.bids[g];
        if (bid.player == 0) continue;
        const std::string name(to_string(static_cast<God>(g)));
        bids.emplace_back(name, json::array({name, bid.player, bid.amount}));
    }
    std::ranges::sort(bids, {}, &std::pair<std::string, json>::first);
    json bid_list = json::array();
    for (auto& entry : bids) bid_list.push_back(std::move(entry.second));
    out["bids"] = bid_list;

    out["apollo_order"] = players_list(state.apollo_order);
    out["bid_cursor"] = state.bid_cursor;
    out["displaced"] = state.displaced.player == 0
                           ? json(nullptr)
                           : json::array({state.displaced.player,
                                          std::string(to_string(state.displaced.god)),
                                          state.displaced.amount});
    json order = json::array();
    for (const ActionSlot& slot : state.action_order) {
        order.push_back(json::array({slot.player, std::string(to_string(slot.god))}));
    }
    out["action_order"] = order;
    out["action_cursor"] = state.action_cursor;
    out["turn"] = json::array({state.turn.recruited, state.turn.temple_discount_used});

    out["battle"] = state.battle.kind == BattleKind::none ? json(nullptr) : json("unsupported");
    json figurines = json::array();
    for (const Figurine& f : state.figurines) {
        figurines.push_back(json::array({std::string(to_string(f.creature)), f.player, f.island}));
    }
    out["figurines"] = figurines;
    out["kraken"] = state.kraken == kNoSea
                        ? json(nullptr)
                        : json::array({board.sea[state.kraken].x, board.sea[state.kraken].y});
    json winners = json::array();
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        if ((state.winners >> (id - 1)) & 1U) winners.push_back(id);
    }
    out["winners"] = winners;
    return out;
}

}  // namespace iraklia
