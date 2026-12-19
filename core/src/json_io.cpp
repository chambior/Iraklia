#include "iraklia/json_io.hpp"

#include <concepts>
#include <algorithm>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include <nlohmann/json.hpp>

namespace iraklia {

using nlohmann::json;

// --- maps ----------------------------------------------------------------------------------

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
        board.build_masks();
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

namespace {

template <class Vec, class Convert>
std::optional<Vec> list_of(const json& items, Convert convert) {
    Vec out;
    if (!items.is_array() || items.size() > Vec::capacity()) return std::nullopt;
    for (const json& item : items) out.push_back(convert(item));
    return out;
}

/// A creature effect: `{"_": "SirenEffect", ...}`. A given hex that is not sea becomes `kNoSea`
/// (target) or `kBadSea` (optional parameter: it must not be mistaken for "absent").
template <class E>
std::expected<E, std::string> effect_from_json(const Board& board, PlayerId buyer, const json& data) {
    const std::string name = data.at("_").get<std::string>();
    const auto sea = [&](const json& j, SeaIndex missing) {
        return board.sea_index(Hex{j.at(0).get<std::int16_t>(), j.at(1).get<std::int16_t>()}).value_or(missing);
    };
    const auto optional_island = [&](const char* key) {
        return data.contains(key) && !data.at(key).is_null() ? data.at(key).get<IslandId>() : IslandId{0};
    };
    if (name == "NoEffect") return E::make(NoEffect{});
    if (name == "FatesEffect") return E::make(FatesEffect{});
    if (name == "SirenEffect") {
        const bool takes = data.contains("take_from") && !data.at("take_from").is_null();
        return E::make(SirenEffect{sea(data.at("target"), kNoSea), takes ? sea(data.at("take_from"), kBadSea) : kNoSea});
    }
    if (name == "PegasusEffect") {
        return E::make(PegasusEffect{data.at("origin").get<IslandId>(), data.at("destination").get<IslandId>(),
                                          data.at("count").get<std::uint8_t>()});
    }
    if (name == "GiantEffect") {
        return E::make(GiantEffect{data.at("island").get<IslandId>(), data.at("slot").get<std::uint8_t>()});
    }
    if (name == "CyclopsEffect") {
        const auto building = building_from_string(data.at("building").get<std::string>());
        if (!building) return std::unexpected("bâtiment inconnu");
        const auto remove = list_of<SmallVec<SlotRef, 4>>(data.value("remove", json::array()), [](const json& j) {
            return SlotRef{j.at(0).get<IslandId>(), j.at(1).get<std::uint8_t>()};
        });
        if (!remove) return std::unexpected("trop d'emplacements à retirer");
        return E::make(CyclopsEffect{data.at("island").get<IslandId>(), data.at("slot").get<std::uint8_t>(),
                                          *building, optional_island("metropolis_island"), *remove});
    }
    if (name == "SphinxEffect") {
        const auto fleets = list_of<SmallVec<SeaIndex, 8>>(data.at("fleets"), [&](const json& j) { return sea(j, kNoSea); });
        const auto troops = list_of<SmallVec<IslandId, 8>>(data.at("troops"), [](const json& j) { return j.get<IslandId>(); });
        if (!fleets || !troops) return std::unexpected("trop de pions à revendre");
        return E::make(SphinxEffect{*fleets, *troops, data.value("priests", std::uint8_t{0}),
                                         data.value("philosophers", std::uint8_t{0})});
    }
    if (name == "HarpyEffect") return E::make(HarpyEffect{data.at("island").get<IslandId>()});
    if (name == "GriffinEffect") return E::make(GriffinEffect{data.at("target").get<PlayerId>()});
    if (name == "SatyrEffect") {
        return E::make(SatyrEffect{data.at("target").get<PlayerId>(), optional_island("metropolis_island")});
    }
    if (name == "DryadEffect") return E::make(DryadEffect{data.at("target").get<PlayerId>()});
    if (name == "FigurineEffect") {
        const auto creature = creature_from_string(data.at("creature").get<std::string>());
        if (!creature) return std::unexpected("créature inconnue");
        return E::make(FigurineEffect{*creature, data.at("island").get<IslandId>()});
    }
    if (name == "PolyphemusEffect") {
        PolyphemusEffect polyphemus;
        polyphemus.island = data.at("island").get<IslandId>();
        const json pushes = data.value("pushes", json::array());
        if (!pushes.is_array() || pushes.size() > polyphemus.pushes.capacity()) {
            return std::unexpected("trop de flottes à repousser");
        }
        for (const json& push : pushes) {
            polyphemus.pushes.push_back(
                Push{sea(push.at(0), kBadSea), push.at(1).is_null() ? kNoSea : sea(push.at(1), kBadSea)});
        }
        return E::make(polyphemus);
    }
    if (name == "KrakenEffect") {
        KrakenEffect kraken;
        kraken.start = sea(data.at("start"), kBadSea);
        const json path = data.value("path", json::array());
        if (!path.is_array() || path.size() > kraken.path.capacity()) return std::unexpected("chemin du Kraken trop long");
        for (const json& cell : path) kraken.path.push_back(sea(cell, kBadSea));
        return E::make(kraken);
    }
    if (name == "SylphEffect") {
        SylphEffect sylph;
        const json& moves = data.at("moves");
        if (!moves.is_array()) return std::unexpected("déplacements de Sylphe attendus");
        const auto push = [&](SeaIndex from, SeaIndex to, unsigned count) {
            if (sylph.moves.size() == sylph.moves.capacity()) return false;
            sylph.moves.push_back(SylphMove{from, to, static_cast<std::uint8_t>(std::min(count, 255U))});
            return true;
        };
        for (const json& move : moves) {
            if (!move.contains("steps")) {  // current format: a one-hex step
                if (!push(sea(move.at("from"), kNoSea), sea(move.at("to"), kNoSea), move.at("count").get<unsigned>())) {
                    return std::unexpected("trop de déplacements pour Sylphe");
                }
                continue;
            }
            // Old format (frozen traces): a group following a path, picking up and leaving ships on the
            // way. It is rewritten as one-hex steps; a case the old engine refused becomes a 0-ship step,
            // which the engine refuses too.
            if (move.at("player").get<PlayerId>() != buyer) return std::unexpected("ces flottes ne sont pas au joueur");
            const json& steps = move.at("steps");
            if (!steps.is_array()) return std::unexpected("trop de cases pour Sylphe");
            int group = move.at("count").get<int>();
            SeaIndex position = sea(move.at("origin"), kNoSea);
            for (const json& step : steps) {
                const SeaIndex to = sea(step.at("to"), kNoSea);
                if (!push(position, to, group < 0 ? 0U : static_cast<unsigned>(group))) {
                    return std::unexpected("trop de cases pour Sylphe");
                }
                if (group <= 0) break;
                group += step.value("pickup", 0) - step.value("drop", 0);
                if (group < 0) {  // more ships left than the group has: refused
                    sylph.moves[sylph.moves.size() - 1].count = 0;
                    break;
                }
                position = to;
            }
        }
        return E::make(sylph);
    }
    if constexpr (std::same_as<E, Effect>) {
        if (name == "ChimeraEffect") {
            const auto pick = creature_from_string(data.at("pick").get<std::string>());
            if (!pick) return std::unexpected("créature inconnue");
            const auto inner = effect_from_json<BasicEffect>(board, buyer, data.at("effect"));
            if (!inner) return std::unexpected(inner.error());
            return E::make(ChimeraEffect{*pick, *inner});
        }
    }
    return std::unexpected("effet inconnu : " + name);
}

}  // namespace

std::expected<Action, std::string> action_from_json(const Board& board, const json& data) {
    try {
        const std::string name = data.at("_").get<std::string>();
        if (name == "PlaceBid") {
            const auto god = god_from_string(data.at("god").get<std::string>());
            if (!god) return std::unexpected("dieu inconnu");
            const long long amount = data.value("amount", 0LL);  // no truncated byte: 300 is not 44
            if (amount < 0 || amount > static_cast<long long>(kMaxBid)) return std::unexpected("offrande hors limites");
            return Action::make(PlaceBid{data.at("player").get<PlayerId>(), *god, static_cast<std::uint8_t>(amount)});
        }
        if (name == "EndTurn") {
            const json& island = data.contains("apollo_island") ? data.at("apollo_island") : json();
            return Action::make(EndTurn{data.at("player").get<PlayerId>(),
                                        island.is_null() ? IslandId{0} : island.get<IslandId>()});
        }
        const auto player = [&] { return data.at("player").get<PlayerId>(); };
        const auto island_list = [&](const char* key) {
            return list_of<SmallVec<IslandId, 4>>(data.at(key), [](const json& j) { return j.get<IslandId>(); });
        };
        if (name == "RecruitFleets") {
            const auto seas = list_of<SmallVec<SeaIndex, 4>>(data.at("seas"), [&](const json& j) {
                const auto index = board.sea_index(Hex{j.at(0).get<std::int16_t>(), j.at(1).get<std::int16_t>()});
                return index.value_or(kNoSea);
            });
            if (!seas) return std::unexpected("trop de cases de mer");
            return Action::make(RecruitFleets{player(), *seas});
        }
        if (name == "RecruitTroops") {
            const auto islands = island_list("islands");
            if (!islands) return std::unexpected("trop d'îles");
            return Action::make(RecruitTroops{player(), *islands});
        }
        if (name == "RecruitPriests") {
            return Action::make(RecruitPriests{player(), data.value("count", std::uint8_t{1})});
        }
        if (name == "RecruitPhilosophers") {
            const auto islands = list_of<SmallVec<IslandId, 2>>(
                data.value("metropolis_islands", json::array()), [](const json& j) { return j.get<IslandId>(); });
            if (!islands) return std::unexpected("trop de Métropoles");
            return Action::make(RecruitPhilosophers{player(), data.value("count", std::uint8_t{1}), *islands});
        }
        if (name == "Build") {
            const json none = nullptr;
            const json& metropolis = data.contains("metropolis_island") ? data.at("metropolis_island") : none;
            const auto remove = list_of<SmallVec<SlotRef, 4>>(
                data.value("remove", json::array()), [](const json& j) {
                    return SlotRef{j.at(0).get<IslandId>(), j.at(1).get<std::uint8_t>()};
                });
            if (!remove) return std::unexpected("trop d'emplacements à retirer");
            return Action::make(Build{player(), data.at("island").get<IslandId>(), data.at("slot").get<std::uint8_t>(),
                                      metropolis.is_null() ? IslandId{0} : metropolis.get<IslandId>(), *remove});
        }
        if (name == "FoundMetropolis") {  // same fields as the Metropolis of `Build`
            const json none = nullptr;
            const json& metropolis = data.contains("metropolis_island") ? data.at("metropolis_island") : none;
            const auto remove = list_of<SmallVec<SlotRef, 4>>(
                data.value("remove", json::array()), [](const json& j) {
                    return SlotRef{j.at(0).get<IslandId>(), j.at(1).get<std::uint8_t>()};
                });
            if (!remove) return std::unexpected("trop d'emplacements à retirer");
            return Action::make(FoundMetropolis{player(), metropolis.is_null() ? IslandId{0} : metropolis.get<IslandId>(),
                                                *remove});
        }
        if (name == "MoveFleets") {
            const auto cell = [&](const json& j) {
                return board.sea_index(Hex{j.at(0).get<std::int16_t>(), j.at(1).get<std::int16_t>()}).value_or(kNoSea);
            };
            const auto steps = list_of<SmallVec<FleetStep, 3>>(data.at("steps"), [&](const json& j) {
                return FleetStep{cell(j.at("to")), j.value("pickup", std::uint8_t{0}), j.value("drop", std::uint8_t{0})};
            });
            if (!steps) return std::unexpected("un déplacement fait 1 à 3 cases");
            return Action::make(MoveFleets{player(), cell(data.at("origin")), data.at("count").get<std::uint8_t>(), *steps});
        }
        if (name == "Retreat") {
            const json& to = data.at("to");
            if (to.is_array()) {
                const auto cell = board.sea_index(Hex{to.at(0).get<std::int16_t>(), to.at(1).get<std::int16_t>()});
                return Action::make(Retreat{player(), cell.value_or(kNoSea), 0});
            }
            return Action::make(Retreat{player(), kNoSea, to.get<IslandId>()});
        }
        if (name == "Stand") return Action::make(Stand{player()});
        if (name == "ReplaceCreature") {
            return Action::make(ReplaceCreature{player(), data.at("slot").get<std::uint8_t>()});
        }
        if (name == "BuyCreature") {
            const auto effect = effect_from_json<Effect>(board, player(), data.at("effect"));
            if (!effect) return std::unexpected(effect.error());
            return Action::make(BuyCreature{player(), data.at("slot").get<std::uint8_t>(), *effect});
        }
        if (name == "MoveTroops") {
            return Action::make(MoveTroops{player(), data.at("origin").get<IslandId>(),
                                           data.at("destination").get<IslandId>(), data.at("count").get<std::uint8_t>()});
        }
        return std::unexpected("action non gérée : " + name);
    } catch (const json::exception& error) {
        return std::unexpected(std::string("action mal formée : ") + error.what());
    }
}

// --- events ----------------------------------------------------------------------------------

namespace {

json name_or_null(Creature creature) {
    return creature == Creature::none ? json(nullptr) : json(std::string(to_string(creature)));
}

json hex_json(Hex hex) { return json::array({hex.x, hex.y}); }

/// The text (`detail`) of `CreatureEffect` events, identical to the Python engine's.
std::string effect_detail(const Board& board, const CreatureEffect& e) {
    const auto n = [](unsigned v) { return std::to_string(v); };
    switch (e.creature) {
        case Creature::fates: return "revenus : " + n(e.values[0]) + " PO";
        case Creature::siren: {  // Python writes the hex with a NamedTuple's repr
            const Hex cell = board.sea[e.values[0]];
            return "flotte prise en Hex(x=" + std::to_string(cell.x) + ", y=" + std::to_string(cell.y) + ")";
        }
        case Creature::giant: return "bâtiment détruit sur l'île " + n(e.values[0]);
        case Creature::sphinx: return n(e.values[0]) + " pion(s) revendus";
        case Creature::harpy: return "troupe retirée de " + n(e.values[0]);
        case Creature::griffin:
            return n(e.values[0]) + " PO volés au joueur " + n(e.values[1]) + " (fortune : " + n(e.values[2]) + " PO)";
        case Creature::satyr: return "Philosophe volé au joueur " + n(e.values[0]);
        case Creature::dryad: return "Prêtre volé au joueur " + n(e.values[0]);
        case Creature::minotaur:
        case Creature::medusa:
        case Creature::chiron: return "figurine posée sur l'île " + n(e.values[0]);
        case Creature::polyphemus:
            if (e.values[2] != 0) return "annulé par une autre figurine";
            return "flottes repoussées de l'île " + n(e.values[0]) + ", " + n(e.values[1]) + " détruite(s)";
        case Creature::kraken: {
            const Hex cell = board.sea[e.values[0]];
            return "Kraken en Hex(x=" + std::to_string(cell.x) + ", y=" + std::to_string(cell.y) + "), " + n(e.values[1]) +
                   " flotte(s) détruite(s)";
        }
        default: return "?";
    }
}

/// The values of `CreatureEffect` events by name (`args`, docs/protocol.md): what `detail` says, for
/// clients that write it in another language.
json effect_args(const Board& board, const CreatureEffect& e) {
    const auto& v = e.values;
    switch (e.creature) {
        case Creature::fates: return {{"gold", v[0]}};
        case Creature::siren: return {{"hex", hex_json(board.sea[v[0]])}};
        case Creature::giant:
        case Creature::harpy:
        case Creature::minotaur:
        case Creature::medusa:
        case Creature::chiron: return {{"island", v[0]}};
        case Creature::sphinx: return {{"count", v[0]}};
        case Creature::griffin: return {{"gold", v[0]}, {"player", v[1]}, {"fortune", v[2]}};
        case Creature::satyr:
        case Creature::dryad: return {{"player", v[0]}};
        case Creature::polyphemus: return {{"island", v[0]}, {"destroyed", v[1]}, {"cancelled", v[2] != 0}};
        case Creature::kraken: return {{"hex", hex_json(board.sea[v[0]])}, {"destroyed", v[1]}};
        default: return json::object();
    }
}

std::string kind_name(BattleKind kind) { return kind == BattleKind::sea ? "sea" : "land"; }

/// Battle location: `[x, y]` for a sea hex, the id for an island.
json where_json(const Board& board, BattleKind kind, std::uint8_t where) {
    return kind == BattleKind::sea ? hex_json(board.sea[where]) : json(where);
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

json event_to_json(const Board& board, const Event& event) {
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
        case EventKind::apollo_income: {
            const auto e = event.get<ApolloIncome>();
            return {{"_", "ApolloIncome"}, {"player", e.player}, {"amount", e.amount},
                    {"prosperity_island", e.prosperity_island == 0 ? json(nullptr) : json(e.prosperity_island)}};
        }
        case EventKind::recruited: {
            const auto e = event.get<Recruited>();
            return {{"_", "Recruited"}, {"player", e.player}, {"unit", std::string(to_string(e.unit))},
                    {"count", e.count}, {"cost", e.cost}};
        }
        case EventKind::built: {
            const auto e = event.get<Built>();
            return {{"_", "Built"}, {"player", e.player}, {"island", e.island}, {"slot", e.slot},
                    {"building", std::string(to_string(e.building))}, {"cost", e.cost}};
        }
        case EventKind::metropolis_created: {
            const auto e = event.get<MetropolisCreated>();
            return {{"_", "MetropolisCreated"}, {"player", e.player}, {"island", e.island}};
        }
        case EventKind::fleets_moved: {
            const auto e = event.get<FleetsMoved>();
            json path = json::array();
            for (const SeaIndex cell : e.path) path.push_back(hex_json(board.sea[cell]));
            return {{"_", "FleetsMoved"}, {"player", e.player}, {"origin", hex_json(board.sea[e.origin])},
                    {"path", path}};
        }
        case EventKind::troops_moved: {
            const auto e = event.get<TroopsMoved>();
            return {{"_", "TroopsMoved"}, {"player", e.player}, {"origin", e.origin},
                    {"destination", e.destination}, {"count", e.count}};
        }
        case EventKind::island_captured: {
            const auto e = event.get<IslandCaptured>();
            return {{"_", "IslandCaptured"}, {"player", e.player}, {"island", e.island}};
        }
        case EventKind::battle_started: {
            const auto e = event.get<BattleStarted>();
            return {{"_", "BattleStarted"}, {"kind", kind_name(e.where_kind)},
                    {"where", where_json(board, e.where_kind, e.where)}, {"attacker", e.attacker},
                    {"attackers", e.attackers}, {"defender", e.defender}};
        }
        case EventKind::assault_resolved: {
            const auto e = event.get<AssaultResolved>();
            return {{"_", "AssaultResolved"}, {"kind", kind_name(e.where_kind)},
                    {"where", where_json(board, e.where_kind, e.where)}, {"attacker_roll", e.attacker_roll},
                    {"defender_roll", e.defender_roll}, {"defense_bonus", e.defense_bonus},
                    {"attackers_left", e.attackers_left}, {"defenders_left", e.defenders_left},
                    {"attacker", e.attacker}, {"defender", e.defender},
                    {"attackers_before", e.attackers_before}, {"defenders_before", e.defenders_before}};
        }
        case EventKind::retreat_offered: {
            const auto e = event.get<RetreatOffered>();
            json options = json::array();
            for (const std::uint8_t option : e.options) options.push_back(where_json(board, e.where_kind, option));
            return {{"_", "RetreatOffered"}, {"player", e.player}, {"options", options}};
        }
        case EventKind::retreated: {
            const auto e = event.get<Retreated>();
            return {{"_", "Retreated"}, {"player", e.player}, {"to", where_json(board, e.where_kind, e.to)}};
        }
        case EventKind::battle_ended: {
            const auto e = event.get<BattleEnded>();
            return {{"_", "BattleEnded"}, {"kind", kind_name(e.where_kind)},
                    {"where", where_json(board, e.where_kind, e.where)},
                    {"winner", e.winner == 0 ? json(nullptr) : json(e.winner)},
                    {"how", e.how == EndedBy::elimination ? "elimination" : "retreat"}};
        }
        case EventKind::creature_bought: {
            const auto e = event.get<CreatureBought>();
            return {{"_", "CreatureBought"}, {"player", e.player}, {"creature", std::string(to_string(e.creature))},
                    {"slot", e.slot}, {"cost", e.cost}};
        }
        case EventKind::creature_effect: {
            const auto e = event.get<CreatureEffect>();
            return {{"_", "CreatureEffect"}, {"player", e.player}, {"creature", std::string(to_string(e.creature))},
                    {"detail", effect_detail(board, e)}, {"args", effect_args(board, e)}};
        }
        case EventKind::track_replaced: {
            const auto e = event.get<TrackReplaced>();
            return {{"_", "TrackReplaced"}, {"player", e.player}, {"slot", e.slot},
                    {"discarded", std::string(to_string(e.discarded))}, {"drawn", name_or_null(e.drawn)}};
        }
        case EventKind::figurines_cancelled: {
            const auto e = event.get<FigurinesCancelled>();
            return {{"_", "FigurinesCancelled"}, {"player", e.player}, {"island", e.island},
                    {"placed", std::string(to_string(e.placed))}, {"removed", std::string(to_string(e.removed))}};
        }
        case EventKind::turn_ended:
            return {{"_", "TurnEnded"}, {"player", event.get<TurnEnded>().player}};
        case EventKind::game_won:
            return {{"_", "GameWon"}, {"winners", players_list(event.get<GameWon>().winners)}};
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


// --- actions -> JSON -------------------------------------------------------------------------

namespace {

json cell_json(const Board& board, SeaIndex cell) { return hex_json(board.sea[cell]); }

json cell_or_null(const Board& board, SeaIndex cell) {
    return cell == kNoSea ? json(nullptr) : cell_json(board, cell);
}

json island_or_null(IslandId island) { return island == 0 ? json(nullptr) : json(island); }

template <class Vec>
json ints_json(const Vec& list) {
    json out = json::array();
    for (const auto value : list) out.push_back(static_cast<int>(value));
    return out;
}

template <std::size_t N>
json slots_json(const SmallVec<SlotRef, N>& list) {
    json out = json::array();
    for (const SlotRef& ref : list) out.push_back(json::array({ref.island, ref.slot}));
    return out;
}

json fleet_move_json(const Board& board, PlayerId player, SeaIndex origin, std::uint8_t count, json steps) {
    return {{"_", "MoveFleets"}, {"player", player}, {"origin", cell_json(board, origin)}, {"count", count},
            {"steps", std::move(steps)}};
}

template <class E>
json effect_to_json(const Board& board, PlayerId buyer, const E& effect) {
    switch (effect.kind()) {
        case EffectKind::nothing: return {{"_", "NoEffect"}};
        case EffectKind::fates: return {{"_", "FatesEffect"}};
        case EffectKind::siren: {
            const auto e = effect.template get<SirenEffect>();
            return {{"_", "SirenEffect"}, {"target", cell_json(board, e.target)},
                    {"take_from", cell_or_null(board, e.take_from)}};
        }
        case EffectKind::pegasus: {
            const auto e = effect.template get<PegasusEffect>();
            return {{"_", "PegasusEffect"}, {"origin", e.origin}, {"destination", e.destination}, {"count", e.count}};
        }
        case EffectKind::giant: {
            const auto e = effect.template get<GiantEffect>();
            return {{"_", "GiantEffect"}, {"island", e.island}, {"slot", e.slot}};
        }
        case EffectKind::cyclops: {
            const auto e = effect.template get<CyclopsEffect>();
            return {{"_", "CyclopsEffect"}, {"island", e.island}, {"slot", e.slot},
                    {"building", std::string(to_string(e.building))},
                    {"metropolis_island", island_or_null(e.metropolis_island)}, {"remove", slots_json(e.remove)}};
        }
        case EffectKind::sphinx: {
            const auto e = effect.template get<SphinxEffect>();
            json fleets = json::array();
            for (const SeaIndex cell : e.fleets) fleets.push_back(cell_json(board, cell));
            return {{"_", "SphinxEffect"}, {"fleets", fleets}, {"troops", ints_json(e.troops)},
                    {"priests", e.priests}, {"philosophers", e.philosophers}};
        }
        case EffectKind::harpy: return {{"_", "HarpyEffect"}, {"island", effect.template get<HarpyEffect>().island}};
        case EffectKind::griffin:
            return {{"_", "GriffinEffect"}, {"target", effect.template get<GriffinEffect>().target}};
        case EffectKind::satyr: {
            const auto e = effect.template get<SatyrEffect>();
            return {{"_", "SatyrEffect"}, {"target", e.target}, {"metropolis_island", island_or_null(e.metropolis_island)}};
        }
        case EffectKind::dryad: return {{"_", "DryadEffect"}, {"target", effect.template get<DryadEffect>().target}};
        case EffectKind::sylph: {
            json moves = json::array();
            for (const SylphMove& move : effect.template get<SylphEffect>().moves) {
                moves.push_back({{"from", cell_json(board, move.from)}, {"to", cell_json(board, move.to)},
                                 {"count", move.count}});
            }
            return {{"_", "SylphEffect"}, {"moves", moves}};
        }
        case EffectKind::chimera: {
            if constexpr (std::same_as<E, Effect>) {
                const auto e = effect.template get<ChimeraEffect>();
                return {{"_", "ChimeraEffect"}, {"pick", std::string(to_string(e.pick))},
                        {"effect", effect_to_json(board, buyer, e.effect)}};
            }
            return nullptr;  // a Chimera cannot contain another one
        }
        case EffectKind::figurine: {
            const auto e = effect.template get<FigurineEffect>();
            return {{"_", "FigurineEffect"}, {"creature", std::string(to_string(e.creature))}, {"island", e.island}};
        }
        case EffectKind::polyphemus: {
            const auto e = effect.template get<PolyphemusEffect>();
            json pushes = json::array();
            for (const Push& push : e.pushes) {
                pushes.push_back(json::array({cell_json(board, push.origin), cell_or_null(board, push.destination)}));
            }
            return {{"_", "PolyphemusEffect"}, {"island", e.island}, {"pushes", pushes}};
        }
        case EffectKind::kraken: {
            const auto e = effect.template get<KrakenEffect>();
            json path = json::array();
            for (const SeaIndex cell : e.path) path.push_back(cell_json(board, cell));
            return {{"_", "KrakenEffect"}, {"start", cell_json(board, e.start)}, {"path", path}};
        }
    }
    return nullptr;
}

}  // namespace

json action_to_json(const Board& board, const Action& action) {
    switch (action.kind()) {
        case ActionKind::place_bid: {
            const auto a = action.get<PlaceBid>();
            return {{"_", "PlaceBid"}, {"player", a.player}, {"god", std::string(to_string(a.god))}, {"amount", a.amount}};
        }
        case ActionKind::end_turn: {
            const auto a = action.get<EndTurn>();
            return {{"_", "EndTurn"}, {"player", a.player}, {"apollo_island", island_or_null(a.apollo_island)}};
        }
        case ActionKind::recruit_fleets: {
            const auto a = action.get<RecruitFleets>();
            json seas = json::array();
            for (const SeaIndex cell : a.seas) seas.push_back(cell_json(board, cell));
            return {{"_", "RecruitFleets"}, {"player", a.player}, {"seas", seas}};
        }
        case ActionKind::recruit_troops: {
            const auto a = action.get<RecruitTroops>();
            return {{"_", "RecruitTroops"}, {"player", a.player}, {"islands", ints_json(a.islands)}};
        }
        case ActionKind::recruit_priests: {
            const auto a = action.get<RecruitPriests>();
            return {{"_", "RecruitPriests"}, {"player", a.player}, {"count", a.count}};
        }
        case ActionKind::recruit_philosophers: {
            const auto a = action.get<RecruitPhilosophers>();
            return {{"_", "RecruitPhilosophers"}, {"player", a.player}, {"count", a.count},
                    {"metropolis_islands", ints_json(a.metropolis_islands)}};
        }
        case ActionKind::build: {
            const auto a = action.get<Build>();
            return {{"_", "Build"}, {"player", a.player}, {"island", a.island}, {"slot", a.slot},
                    {"metropolis_island", island_or_null(a.metropolis_island)}, {"remove", slots_json(a.remove)}};
        }
        case ActionKind::move_fleets: {
            const auto a = action.get<MoveFleets>();
            json steps = json::array();
            for (const FleetStep& step : a.steps) {
                steps.push_back({{"_", "FleetStep"}, {"to", cell_json(board, step.to)}, {"pickup", step.pickup},
                                 {"drop", step.drop}});
            }
            return fleet_move_json(board, a.player, a.origin, a.count, std::move(steps));
        }
        case ActionKind::move_troops: {
            const auto a = action.get<MoveTroops>();
            return {{"_", "MoveTroops"}, {"player", a.player}, {"origin", a.origin}, {"destination", a.destination},
                    {"count", a.count}};
        }
        case ActionKind::retreat: {
            const auto a = action.get<Retreat>();
            return {{"_", "Retreat"}, {"player", a.player},
                    {"to", a.sea != kNoSea ? cell_json(board, a.sea) : json(a.island)}};
        }
        case ActionKind::stand: return {{"_", "Stand"}, {"player", action.get<Stand>().player}};
        case ActionKind::buy_creature: {
            const auto a = action.get<BuyCreature>();
            return {{"_", "BuyCreature"}, {"player", a.player}, {"slot", a.slot},
                    {"effect", effect_to_json(board, a.player, a.effect)}};
        }
        case ActionKind::replace_creature: {
            const auto a = action.get<ReplaceCreature>();
            return {{"_", "ReplaceCreature"}, {"player", a.player}, {"slot", a.slot}};
        }
        case ActionKind::found_metropolis: {
            const auto a = action.get<FoundMetropolis>();
            return {{"_", "FoundMetropolis"}, {"player", a.player},
                    {"metropolis_island", island_or_null(a.metropolis_island)}, {"remove", slots_json(a.remove)}};
        }
    }
    return nullptr;
}

// --- snapshot ------------------------------------------------------------------------------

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
    // absent while no Temple discount has been used this round: frozen traces lack this field
    json used = json::array();
    bool any_used = false;
    for (std::size_t i = 0; i < state.player_count; ++i) {
        used.push_back(state.players[i].temples_used);
        any_used = any_used || state.players[i].temples_used != 0;
    }
    if (any_used) out["temples_used"] = used;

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

    std::vector<std::pair<std::string, json>> bids;  // sorted by god name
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

    const Battle& battle = state.battle;
    out["battle"] = battle.kind == BattleKind::none
                        ? json(nullptr)
                        : json::array({kind_name(battle.kind), where_json(board, battle.kind, battle.where),
                                       battle.attacker, battle.attackers, battle.defender,
                                       battle.deciding == 0 ? json(nullptr) : json(battle.deciding)});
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
    // absent when nobody has a Metropolis to found: frozen traces lack this field
    if (state.pending_metropolis != 0) out["pending_metropolis"] = state.pending_metropolis;
    // last island (1.0.4): absent when 0, as above
    if (state.pending_clear_track != 0) out["pending_clear_track"] = state.pending_clear_track;
    if (state.last_island_attacker != 0) out["last_island_attacker"] = state.last_island_attacker;
    return out;
}


// --- protocol view ---------------------------------------------------------------------------

json state_view(const Board& board, const State& state, PlayerId player) {
    json out;
    json players = json::array();
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        const PlayerState& p = state.player(id);
        players.push_back({{"_", "PlayerState"}, {"id", id}, {"gold", id == player ? json(p.gold) : json(nullptr)},
                           {"priests", p.priests}, {"philosophers", p.philosophers}, {"temples_used", p.temples_used}});
    }
    out["players"] = players;

    // The Python engine's dicts come out as lists of pairs, or as `{}` when empty.
    json owners = json::array(), buildings = json::array(), prosperity = json::array(), troops = json::array(),
         fleets = json::array();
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
            troops.push_back(json::array({id, json::array({state.troops[id].owner(), state.troops[id].count()})}));
        }
    }
    for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
        const UnitStack stack = state.fleets[cell];
        if (stack.empty()) continue;
        fleets.push_back(json::array({cell_json(board, static_cast<SeaIndex>(cell)),
                                      json::array({stack.owner(), stack.count()})}));
    }
    const auto dict = [](json list) { return list.empty() ? json::object() : list; };
    out["island_owner"] = owners;
    out["buildings"] = buildings;
    out["extra_prosperity"] = dict(prosperity);
    out["fleets"] = dict(fleets);
    out["troops"] = dict(troops);

    out["cycle"] = state.cycle;
    out["phase"] = std::string(to_string(state.phase));
    out["turn_order"] = players_list(state.turn_order);
    json track = json::array(), discard = json::array();
    for (const Creature c : state.creature_track) track.push_back(name_or_null(c));
    for (const Creature c : state.creature_discard) discard.push_back(name_or_null(c));
    out["creature_track"] = track;
    out["creature_draw"] = state.creature_draw.size();
    out["creature_discard"] = discard;
    out["gods_visible"] = gods_list(state.gods_visible);
    out["gods_hidden"] = state.gods_hidden.size();

    json bids = json::object();
    for (std::size_t g = 1; g < kGodCount; ++g) {
        const Bid& bid = state.bids[g];
        if (bid.player == 0) continue;
        bids[std::string(to_string(static_cast<God>(g)))] = {{"_", "Bid"}, {"player", bid.player}, {"amount", bid.amount}};
    }
    out["bids"] = bids;
    out["apollo_order"] = players_list(state.apollo_order);
    out["bid_cursor"] = state.bid_cursor;
    out["displaced"] = state.displaced.player == 0
                           ? json(nullptr)
                           : json::array({state.displaced.player, std::string(to_string(state.displaced.god)),
                                          state.displaced.amount});
    json order = json::array();
    for (const ActionSlot& slot : state.action_order) {
        order.push_back(json::array({slot.player, std::string(to_string(slot.god))}));
    }
    out["action_order"] = order;
    out["action_cursor"] = state.action_cursor;
    // Temple discounts already used by the acting player (this turn, or this round in 1.0.4).
    std::uint8_t temples_used = state.turn.temple_discount_used;
    if (board.rules.temple_once_per_cycle && state.phase == Phase::actions && state.action_cursor < state.action_order.size()) {
        temples_used = state.player(state.action_order[state.action_cursor].player).temples_used;
    }
    out["turn"] = {{"_", "TurnState"}, {"recruited", state.turn.recruited},
                   {"temple_discount_used", temples_used}};

    const Battle& battle = state.battle;
    out["battle"] = battle.kind == BattleKind::none
                        ? json(nullptr)
                        : json({{"_", "Battle"}, {"kind", kind_name(battle.kind)},
                                {"where", where_json(board, battle.kind, battle.where)},
                                {"attacker", battle.attacker}, {"attackers", battle.attackers},
                                {"defender", battle.defender},
                                {"deciding", battle.deciding == 0 ? json(nullptr) : json(battle.deciding)}});
    json figurines = json::array();
    for (const Figurine& f : state.figurines) {
        figurines.push_back({{"_", "Figurine"}, {"creature", std::string(to_string(f.creature))},
                             {"player", f.player}, {"island", f.island}});
    }
    out["figurines"] = figurines;
    out["kraken"] = cell_or_null(board, state.kraken);
    json winners = json::array();
    for (PlayerId id = 1; id <= state.player_count; ++id) {
        if ((state.winners >> (id - 1)) & 1U) winners.push_back(id);
    }
    out["winners"] = winners;
    out["pending_metropolis"] = state.pending_metropolis;  // 0: no Metropolis to found
    out["pending_clear_track"] = state.pending_clear_track;  // 0: no creatures to buy by force
    out["last_island_attacker"] = state.last_island_attacker;  // 0: no last island taken this turn
    return out;
}

// --- snapshot -> state ----------------------------------------------------------------------

namespace {

struct BadSnapshot : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void check(bool ok, const char* what) {
    if (!ok) throw BadSnapshot(what);
}

PlayerId player_id(const json& j, int max = static_cast<int>(kMaxPlayers)) {
    const int id = j.get<int>();
    check(id >= 0 && id <= max, "identifiant de joueur hors limites");
    return static_cast<PlayerId>(id);
}

IslandId island_id(const json& j) {
    const int id = j.get<int>();
    check(id >= 1 && id < static_cast<int>(kMaxIslands), "identifiant d'île hors limites");
    return static_cast<IslandId>(id);
}

God god_of(const json& j) {
    const auto god = god_from_string(j.get<std::string>());
    check(god.has_value(), "dieu inconnu");
    return *god;
}

Creature creature_of(const json& j) {
    if (j.is_null()) return Creature::none;
    const auto creature = creature_from_string(j.get<std::string>());
    check(creature.has_value(), "créature inconnue");
    return *creature;
}

}  // namespace

std::expected<State, std::string> state_from_snapshot(const Board& board, const json& d) {
    try {
        State s;
        s.cycle = d.at("cycle").get<std::uint16_t>();
        const auto phase = phase_from_string(d.at("phase").get<std::string>());
        check(phase.has_value(), "phase inconnue");
        s.phase = *phase;

        const json& players = d.at("players");
        check(players.size() == board.players, "nombre de joueurs différent de la carte");
        s.player_count = board.players;
        for (std::size_t i = 0; i < players.size(); ++i) {
            s.players[i] = PlayerState{players[i].at(0).get<std::uint16_t>(),
                                       players[i].at(1).get<std::uint8_t>(),
                                       players[i].at(2).get<std::uint8_t>()};
        }
        if (const auto used = d.find("temples_used"); used != d.end()) {  // absent: no discount used
            check(used->size() == board.players, "temples_used : un nombre par joueur");
            for (std::size_t i = 0; i < used->size(); ++i) s.players[i].temples_used = (*used)[i].get<std::uint8_t>();
        }
        for (const json& e : d.at("island_owner")) s.island_owner[island_id(e.at(0))] = player_id(e.at(1));
        for (const json& e : d.at("buildings")) {
            const IslandId id = island_id(e.at(0));
            check(e.at(1).size() == board.islands[id].size, "emplacements différents de la carte");
            for (std::size_t slot = 0; slot < e.at(1).size(); ++slot) {
                const json& name = e.at(1)[slot];
                if (name.is_null()) continue;
                const auto building = building_from_string(name.get<std::string>());
                check(building.has_value(), "bâtiment inconnu");
                s.buildings[id][slot] = *building;
            }
        }
        for (const json& e : d.at("extra_prosperity")) s.extra_prosperity[island_id(e.at(0))] = e.at(1).get<std::uint8_t>();
        for (const json& e : d.at("troops")) {
            s.troops[island_id(e.at(0))] = UnitStack(player_id(e.at(1)), e.at(2).get<std::uint8_t>());
        }
        for (const json& e : d.at("fleets")) {
            const auto cell = board.sea_index(Hex{e.at(0).get<std::int16_t>(), e.at(1).get<std::int16_t>()});
            check(cell.has_value(), "flotte hors de la mer");
            s.fleets[*cell] = UnitStack(player_id(e.at(2)), e.at(3).get<std::uint8_t>());
        }

        for (const json& p : d.at("turn_order")) s.turn_order.push_back(player_id(p));
        const json& track = d.at("creature_track");
        check(track.size() == kTrackSlots, "la piste a trois cases");
        for (std::size_t i = 0; i < kTrackSlots; ++i) s.creature_track[i] = creature_of(track[i]);
        for (const json& c : d.at("creature_draw")) s.creature_draw.push_back(creature_of(c));
        for (const json& c : d.at("creature_discard")) s.creature_discard.push_back(creature_of(c));
        for (const json& g : d.at("gods_visible")) s.gods_visible.push_back(god_of(g));
        for (const json& g : d.at("gods_hidden")) s.gods_hidden.push_back(god_of(g));

        for (const json& e : d.at("bids")) {
            s.bids[static_cast<std::size_t>(god_of(e.at(0)))] = Bid{player_id(e.at(1)), e.at(2).get<std::uint8_t>()};
        }
        for (const json& p : d.at("apollo_order")) s.apollo_order.push_back(player_id(p));
        s.bid_cursor = d.at("bid_cursor").get<std::uint8_t>();
        if (const json& dis = d.at("displaced"); !dis.is_null()) {
            s.displaced = Displaced{player_id(dis.at(0)), god_of(dis.at(1)), dis.at(2).get<std::uint8_t>()};
        }
        for (const json& e : d.at("action_order")) s.action_order.push_back({player_id(e.at(0)), god_of(e.at(1))});
        s.action_cursor = d.at("action_cursor").get<std::uint8_t>();
        s.turn = TurnState{d.at("turn").at(0).get<std::uint8_t>(), d.at("turn").at(1).get<std::uint8_t>()};

        if (const json& b = d.at("battle"); !b.is_null()) {
            const std::string kind = b.at(0).get<std::string>();
            check(kind == "sea" || kind == "land", "type de combat inconnu");
            s.battle.kind = kind == "sea" ? BattleKind::sea : BattleKind::land;
            if (s.battle.kind == BattleKind::sea) {
                const auto cell = board.sea_index(Hex{b.at(1).at(0).get<std::int16_t>(), b.at(1).at(1).get<std::int16_t>()});
                check(cell.has_value(), "combat hors de la mer");
                s.battle.where = *cell;
            } else {
                s.battle.where = island_id(b.at(1));
            }
            s.battle.attacker = player_id(b.at(2));
            s.battle.attackers = b.at(3).get<std::uint8_t>();
            s.battle.defender = player_id(b.at(4));
            s.battle.deciding = b.at(5).is_null() ? PlayerId{0} : player_id(b.at(5));
        }
        check(d.at("figurines").size() <= s.figurines.capacity(), "trop de figurines");
        for (const json& f : d.at("figurines")) {
            const auto creature = creature_from_string(f.at(0).get<std::string>());
            check(creature.has_value(), "créature inconnue");
            s.figurines.push_back(Figurine{*creature, player_id(f.at(1)), island_id(f.at(2))});
        }
        if (!d.at("kraken").is_null()) {
            const json& k = d.at("kraken");
            const auto cell = board.sea_index(Hex{k.at(0).get<std::int16_t>(), k.at(1).get<std::int16_t>()});
            check(cell.has_value(), "Kraken hors de la mer");
            s.kraken = *cell;
        }
        for (const json& w : d.at("winners")) {
            s.winners = static_cast<std::uint8_t>(s.winners | (1U << (player_id(w) - 1)));
        }
        if (const auto pending = d.find("pending_metropolis"); pending != d.end()) {  // absent: nobody
            s.pending_metropolis = player_id(*pending, static_cast<int>(board.players));
        }
        if (const auto pending = d.find("pending_clear_track"); pending != d.end()) {
            s.pending_clear_track = player_id(*pending, static_cast<int>(board.players));
        }
        if (const auto attacker = d.find("last_island_attacker"); attacker != d.end()) {
            s.last_island_attacker = player_id(*attacker, static_cast<int>(board.players));
        }
        return s;
    } catch (const BadSnapshot& error) {
        return std::unexpected(std::string("instantané invalide : ") + error.what());
    } catch (const json::exception& error) {
        return std::unexpected(std::string("instantané mal formé : ") + error.what());
    }
}

json rules_to_json(const Rules& rules) {
    return {{"version", kRulesVersion},
            {"priests", rules.priests},
            {"philosophers", rules.philosophers},
            {"bid_cap", rules.bid_cap},
            {"chimera_reshuffle", rules.chimera_reshuffle},
            {"fleet_pickup", rules.fleet_pickup},
            {"zephyr_jump", rules.zephyr_jump},
            {"figurines_until_first_turn", rules.figurines_until_first_turn},
            {"polyphemus_blocks_passage", rules.polyphemus_blocks_passage},
            {"temple_once_per_cycle", rules.temple_once_per_cycle},
            {"last_island_proof", rules.last_island_proof},
            {"mandatory_effects", rules.mandatory_effects},
            {"figurines_coexist", rules.figurines_coexist},
            {"refill_cheapest_first", rules.refill_cheapest_first},
            {"shuffle_starts", rules.shuffle_starts}};
}

std::expected<Rules, std::string> rules_from_json(const json& data) {
    if (!data.is_object()) return std::unexpected(std::string("règles : objet JSON attendu"));
    Rules rules{};
    if (const auto v = data.find("version"); v != data.end()) {
        if (!v->is_string()) return std::unexpected(std::string("règles : version invalide"));
        const std::string version = v->get<std::string>();
        if (version == "1.0.0") rules = kRules_1_0_0;
        else if (version == "1.0.2") rules = kRules_1_0_2;
        else if (version == "1.0.3") rules = kRules_1_0_3;
        else if (version == "1.0.4") rules = kRules_1_0_4;
        else if (version == "1.0.8") rules = kRules_1_0_8;
        else if (version != kRulesVersion) return std::unexpected("règles : version inconnue (" + version + ")");
    }
    for (const auto& [key, value] : data.items()) {
        if (key == "version") continue;
        std::uint8_t* number = key == "priests"        ? &rules.priests
                               : key == "philosophers" ? &rules.philosophers
                               : key == "bid_cap"      ? &rules.bid_cap
                                                       : nullptr;
        bool* flag = key == "chimera_reshuffle"            ? &rules.chimera_reshuffle
                     : key == "fleet_pickup"               ? &rules.fleet_pickup
                     : key == "zephyr_jump"                ? &rules.zephyr_jump
                     : key == "figurines_until_first_turn" ? &rules.figurines_until_first_turn
                     : key == "polyphemus_blocks_passage"  ? &rules.polyphemus_blocks_passage
                     : key == "temple_once_per_cycle"      ? &rules.temple_once_per_cycle
                     : key == "last_island_proof"          ? &rules.last_island_proof
                     : key == "mandatory_effects"          ? &rules.mandatory_effects
                     : key == "figurines_coexist"          ? &rules.figurines_coexist
                     : key == "refill_cheapest_first"      ? &rules.refill_cheapest_first
                     : key == "shuffle_starts"             ? &rules.shuffle_starts
                                                           : nullptr;
        if (number != nullptr) {
            if (!value.is_number_integer() || value.get<long long>() < 0 || value.get<long long>() > 255) {
                return std::unexpected("règles : " + key + " doit être un entier de 0 à 255");
            }
            *number = static_cast<std::uint8_t>(value.get<int>());
        } else if (flag != nullptr) {
            if (!value.is_boolean()) return std::unexpected("règles : " + key + " doit valoir true ou false");
            *flag = value.get<bool>();
        } else {
            return std::unexpected("règles : champ inconnu (" + key + ")");
        }
    }
    return rules;
}

}  // namespace iraklia
