// Game state as the server sends it (mirrors server/src/iraklia/serial.py `state_view`).
// Dictionaries with non-string keys arrive as lists of [key, value] pairs.
#pragma once
#include "board.hpp"
#include "i18n.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace iraklia {

struct PlayerInfo {
    int id = 0;
    std::optional<int> gold;  // nil for the other players
    int priests = 0;
    int philosophers = 0;
    int temples_used = 0;  // Temple discounts used this round (1.0.4; absent before: 0)
};

struct BidInfo { int player = 0; int amount = 0; };
struct Figurine { std::string creature; int player = 0; int island = 0; };

struct BattleInfo {
    std::string kind;  // "sea" or "land"
    std::optional<Hex> sea_where;  // sea battle
    int island = 0;                // land battle
    int attacker = 0, attackers = 0, defender = 0;
    std::optional<int> deciding;  // player who must choose: retreat or stand
};

// Game rules, received with joined and lobby (see Rules in core/include/iraklia/board.hpp and
// docs/rules.md §8). A server older than 1.0.3 sends none: the 1.0.2 rules apply then.
struct RoomRules {
    int priests = 0, philosophers = 0;  // 0: no limit (1.0.9); an older server sends 18 and 17
    int bid_cap = 0;                      // 0: no cap
    bool chimera_reshuffle = true;
    bool fleet_pickup = true;
    bool zephyr_jump = false;               // Zephyr: a single move of up to 10 hexes
    bool polyphemus_blocks_passage = true;  // a Polyphemus shore cannot be crossed
    bool figurines_coexist = false;         // variant: two figurines on one island both stay
    bool last_island_proof = false;         // 1.0.4: end-of-game proof to take a last island
    bool shuffle_starts = false;            // 1.0.9: the map's starts are shuffled among the seats

    static RoomRules from_json(const nlohmann::json& j) {
        RoomRules r;
        if (!j.is_object() || j.empty()) {  // 1.0.2 server: offering capped at 20, shore crossable
            r.bid_cap = 20;
            r.polyphemus_blocks_passage = false;
            r.priests = 18;
            r.philosophers = 17;
            return r;
        }
        r.priests = j.value("priests", r.priests);
        r.philosophers = j.value("philosophers", r.philosophers);
        r.bid_cap = j.value("bid_cap", r.bid_cap);
        r.chimera_reshuffle = j.value("chimera_reshuffle", r.chimera_reshuffle);
        r.fleet_pickup = j.value("fleet_pickup", r.fleet_pickup);
        r.zephyr_jump = j.value("zephyr_jump", r.zephyr_jump);
        r.polyphemus_blocks_passage = j.value("polyphemus_blocks_passage", r.polyphemus_blocks_passage);
        r.figurines_coexist = j.value("figurines_coexist", r.figurines_coexist);
        r.last_island_proof = j.value("last_island_proof", r.last_island_proof);  // absent before 1.0.4
        r.shuffle_starts = j.value("shuffle_starts", r.shuffle_starts);            // absent before 1.0.9
        return r;
    }
    // Variants in effect, one line each (none: official rules).
    std::vector<std::string> variants() const {
        std::vector<std::string> out;
        if (bid_cap != 0) out.push_back(i18n::trf("offrande plafonnée à {}", {i18n::num(bid_cap)}));
        if (priests != 0 || philosophers != 0) {
            const char* unlimited = i18n::tr("sans limite de");
            out.push_back(i18n::trf("matériel : {} Prêtres, {} Philosophes", {priests ? i18n::num(priests) : unlimited,
                                                                               philosophers ? i18n::num(philosophers) : unlimited}));
        }
        if (zephyr_jump) out.push_back(i18n::tr("Zéphyr : un seul déplacement jusqu'à 10 cases"));
        if (!chimera_reshuffle) out.push_back(i18n::tr("Chimère sans remélange"));
        if (!fleet_pickup) out.push_back(i18n::tr("pas de ramassage de navires"));
        if (!polyphemus_blocks_passage) out.push_back(i18n::tr("rivage d'un Polyphème traversable"));
        if (figurines_coexist) out.push_back(i18n::tr("figurines cumulables sur une île"));
        return out;
    }
};

struct GameView {
    RoomRules rules;  // not in the sent state: set by the client from joined / lobby
    int cycle = 0;
    std::string phase;  // "offerings", "actions" or "finished"
    std::vector<PlayerInfo> players;
    std::map<int, int> island_owner;
    std::map<int, std::vector<std::optional<std::string>>> buildings;
    std::map<int, int> extra_prosperity;
    std::map<Hex, std::pair<int, int>> fleets;  // hex -> (player, count)
    std::map<int, std::pair<int, int>> troops;  // island -> (player, count)
    std::vector<std::optional<std::string>> creature_track;
    int creature_draw = 0;
    std::vector<std::string> creature_discard;
    std::vector<std::string> gods_visible;
    std::map<std::string, BidInfo> bids;
    std::vector<int> turn_order;
    int bid_cursor = 0;
    std::optional<std::pair<int, std::string>> displaced;  // (displaced player, lost god)
    int displaced_amount = 0;                              // their bid, left in place meanwhile
    std::vector<std::pair<int, std::string>> action_order;
    int action_cursor = 0;
    std::vector<int> apollo_order;
    std::optional<BattleInfo> battle;
    std::vector<Figurine> figurines;
    std::optional<Hex> kraken;
    std::vector<int> winners;
    int pending_metropolis = 0;  // player who must found a Metropolis after a conquest (0: nobody)
    int pending_clear_track = 0;  // last island taken: player who must buy the remaining creatures (0: nobody)
    int turn_temple_used = 0;  // Temple discounts already used this turn
    int turn_recruited = 0;  // god's units already recruited this turn (the price rises with each unit)
    int undo = 0;  // moves the acting player can still undo (server 1.0.5; 0 before)
    std::string undo_after;  // what closed undo: griffin, dice, draw, decision, resume; empty: start of the god

    const PlayerInfo* player(int id) const {
        for (const auto& p : players) if (p.id == id) return &p;
        return nullptr;
    }
    // Player who must bid (offerings phase), if any.
    std::optional<int> bidder() const {
        if (phase != "offerings") return std::nullopt;
        if (displaced) return displaced->first;
        if (bid_cursor < 0 || bid_cursor >= static_cast<int>(turn_order.size())) return std::nullopt;
        return turn_order[static_cast<std::size_t>(bid_cursor)];
    }
    // Player who must act (actions phase): the one deciding a battle, otherwise the god's player.
    std::optional<int> actor() const {
        if (phase != "actions") return std::nullopt;
        if (battle && battle->deciding) return battle->deciding;
        if (action_cursor < 0 || action_cursor >= static_cast<int>(action_order.size()))
            return std::nullopt;
        return action_order[static_cast<std::size_t>(action_cursor)].first;
    }
    // God of the acting player.
    std::optional<std::string> acting_god() const {
        if (phase != "actions" || action_cursor < 0 ||
            action_cursor >= static_cast<int>(action_order.size()))
            return std::nullopt;
        return action_order[static_cast<std::size_t>(action_cursor)].second;
    }
    // Number of islands the player has.
    int islands_of(int seat) const {
        int n = 0;
        for (const auto& [island, owner] : island_owner) n += owner == seat ? 1 : 0;
        return n;
    }
    // Does the acting player place the cornucopia? Only the round's first Apollo pawn places
    // it, and only if it has an island (without one, it ends its turn without naming one: engine, EndTurn).
    bool places_cornucopia(int seat) const {
        if (acting_god() != std::optional<std::string>("apollo") || actor() != seat) return false;
        std::size_t first = 0;
        while (first < action_order.size() && action_order[first].second != "apollo") ++first;
        return static_cast<int>(first) == action_cursor && islands_of(seat) > 0;
    }
};

namespace detail {

inline Hex hex_of(const nlohmann::json& j) { return {j.at(0).get<int>(), j.at(1).get<int>()}; }

template <class F>
void each_pair(const nlohmann::json& j, F&& f) {
    for (const auto& kv : j) f(kv.at(0), kv.at(1));
}

inline std::vector<int> ints(const nlohmann::json& j) { return j.get<std::vector<int>>(); }

}  // namespace detail

// Throws (nlohmann::json::exception or std::runtime_error) if the state is malformed.
inline GameView game_view_from_json(const nlohmann::json& j) {
    using detail::each_pair;
    using detail::hex_of;
    GameView v;
    v.cycle = j.at("cycle").get<int>();
    v.phase = j.at("phase").get<std::string>();
    if (v.phase != "offerings" && v.phase != "actions" && v.phase != "finished")
        throw std::runtime_error(i18n::trf("phase inconnue : {}", {v.phase}));
    for (const auto& p : j.at("players")) {
        PlayerInfo info;
        info.id = p.at("id").get<int>();
        if (!p.at("gold").is_null()) info.gold = p.at("gold").get<int>();
        info.priests = p.at("priests").get<int>();
        info.philosophers = p.at("philosophers").get<int>();
        info.temples_used = p.value("temples_used", 0);
        v.players.push_back(info);
    }
    each_pair(j.at("island_owner"), [&](const auto& k, const auto& x) { v.island_owner[k.template get<int>()] = x.template get<int>(); });
    each_pair(j.at("extra_prosperity"), [&](const auto& k, const auto& x) { v.extra_prosperity[k.template get<int>()] = x.template get<int>(); });
    each_pair(j.at("buildings"), [&](const auto& k, const auto& slots) {
        std::vector<std::optional<std::string>> out;
        for (const auto& s : slots) out.push_back(s.is_null() ? std::nullopt : std::optional<std::string>(s.template get<std::string>()));
        v.buildings[k.template get<int>()] = out;
    });
    each_pair(j.at("fleets"), [&](const auto& pos, const auto& x) { v.fleets[hex_of(pos)] = {x.at(0).template get<int>(), x.at(1).template get<int>()}; });
    each_pair(j.at("troops"), [&](const auto& isl, const auto& x) { v.troops[isl.template get<int>()] = {x.at(0).template get<int>(), x.at(1).template get<int>()}; });
    for (const auto& c : j.at("creature_track"))
        v.creature_track.push_back(c.is_null() ? std::nullopt : std::optional<std::string>(c.get<std::string>()));
    v.creature_draw = j.at("creature_draw").get<int>();
    v.creature_discard = j.at("creature_discard").get<std::vector<std::string>>();
    v.gods_visible = j.at("gods_visible").get<std::vector<std::string>>();
    for (const auto& [god, bid] : j.at("bids").items())
        v.bids[god] = {bid.at("player").get<int>(), bid.at("amount").get<int>()};
    v.turn_recruited = j.at("turn").at("recruited").get<int>();
    v.turn_temple_used = j.at("turn").at("temple_discount_used").get<int>();
    v.turn_order = detail::ints(j.at("turn_order"));
    v.bid_cursor = j.at("bid_cursor").get<int>();
    if (!j.at("displaced").is_null()) {
        v.displaced = std::pair{j.at("displaced").at(0).get<int>(), j.at("displaced").at(1).get<std::string>()};
        v.displaced_amount = j.at("displaced").at(2).get<int>();
    }
    for (const auto& a : j.at("action_order"))
        v.action_order.emplace_back(a.at(0).get<int>(), a.at(1).get<std::string>());
    v.action_cursor = j.at("action_cursor").get<int>();
    v.apollo_order = detail::ints(j.at("apollo_order"));
    if (const auto& b = j.at("battle"); !b.is_null()) {
        BattleInfo info;
        info.kind = b.at("kind").get<std::string>();
        if (info.kind == "sea") info.sea_where = hex_of(b.at("where"));
        else info.island = b.at("where").get<int>();
        info.attacker = b.at("attacker").get<int>();
        info.attackers = b.at("attackers").get<int>();
        info.defender = b.at("defender").get<int>();
        if (!b.at("deciding").is_null()) info.deciding = b.at("deciding").get<int>();
        v.battle = info;
    }
    for (const auto& f : j.at("figurines"))
        v.figurines.push_back({f.at("creature").get<std::string>(), f.at("player").get<int>(), f.at("island").get<int>()});
    if (!j.at("kraken").is_null()) v.kraken = hex_of(j.at("kraken"));
    v.winners = detail::ints(j.at("winners"));
    v.pending_metropolis = j.value("pending_metropolis", 0);
    v.undo = j.value("undo", 0);
    if (const auto u = j.find("undo_after"); u != j.end() && u->is_string()) v.undo_after = u->get<std::string>();
    v.pending_clear_track = j.value("pending_clear_track", 0);
    return v;
}

}  // namespace iraklia
