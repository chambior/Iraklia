#include "iraklia/bots/view.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

#include "iraklia/json_io.hpp"

namespace iraklia::bots {

using nlohmann::json;

namespace {

// Les nombres d'un texte, dans l'ordre (« 3 PO volés au joueur 2 (fortune : 7 PO) » -> 3, 2, 7).
std::vector<int> numbers(const std::string& text) {
    std::vector<int> out;
    int value = -1;
    for (const char c : text) {
        if (std::isdigit(static_cast<unsigned char>(c))) {
            value = (value < 0 ? 0 : value * 10) + (c - '0');
        } else if (value >= 0) {
            out.push_back(value);
            value = -1;
        }
    }
    if (value >= 0) out.push_back(value);
    return out;
}

int as_player(const json& j) { return j.is_number_integer() ? j.get<int>() : 0; }

// Une liste de paires, ou `{}` quand le dictionnaire Python était vide.
const json& pairs(const json& j) {
    static const json empty = json::array();
    return j.is_array() ? j : empty;
}

}  // namespace

GoldTracker::GoldTracker() { gold_.fill(kStartingGold); }

void GoldTracker::on_events(const json& events) {
    if (!events.is_array() || events.empty()) return;
    for (const json& e : events) {
        if (e.value("_", "") != "TurnRewound") continue;
        // Les coups annulés ont chacun eu leur update avec leurs événements : on revient avant eux.
        const std::size_t undone = e.value("undone", 0U);
        if (undone > 0 && undone <= before_.size()) {
            gold_ = before_[before_.size() - undone];
            before_.resize(before_.size() - undone);
        }
        return;
    }
    before_.push_back(gold_);
    if (before_.size() > 256) before_.erase(before_.begin());
    const auto add = [&](int player, int amount) {
        if (player >= 1 && player <= static_cast<int>(kMaxPlayers)) gold_[player] = std::max(0, gold_[player] + amount);
    };
    const bool creature = std::ranges::any_of(events, [](const json& e) { return e.value("_", "") == "CreatureBought"; });
    bool moved = false;
    for (const json& e : events) {
        const std::string type = e.value("_", "");
        if (type == "FleetsMoved" || type == "TroopsMoved") {
            if (!creature && !moved) add(as_player(e.at("player")), -1);
            moved = true;
        } else if (type == "IncomeReceived" || type == "ApolloIncome") {
            add(as_player(e.at("player")), e.at("amount").get<int>());
        } else if (type == "OfferingsPaid") {
            for (const json& p : e.at("payments")) add(p.at(0).get<int>(), -p.at(1).get<int>());
        } else if (type == "Recruited" || type == "Built" || type == "CreatureBought") {
            add(as_player(e.at("player")), -e.at("cost").get<int>());
        } else if (type == "TrackReplaced") {
            add(as_player(e.at("player")), -1);  // Zeus : remplacer une créature visible coûte 1 PO
        } else if (type == "CreatureEffect") {
            const std::string which = e.value("creature", "");
            const std::vector<int> n = numbers(e.value("detail", ""));
            const int player = as_player(e.at("player"));
            if (which == "fates" && !n.empty()) {
                add(player, n[0]);
            } else if (which == "sphinx" && !n.empty()) {
                add(player, 2 * n[0]);  // chaque pion revendu rapporte 2 PO
            } else if (which == "griffin" && n.size() >= 2) {
                add(player, n[0]);
                add(n[1], -n[0]);
            }
        }
    }
}

std::expected<State, std::string> state_from_view(const Board& board, const json& view, PlayerId seat,
                                                 const GoldTracker& gold, Pcg32Rng& rng) {
    try {
        json s;
        s["cycle"] = view.at("cycle");
        s["phase"] = view.at("phase");

        // Pendant les offrandes, un adversaire peut payer celles qu'il a en cours : c'est un minimum pour son
        // or (le suivi peut être bas, par exemple après la reprise d'une partie, où il repart de l'or de
        // départ). Coût comme `offerings_cost` : les Prêtres économisent, au moins 1 PO par offrande.
        std::array<int, kMaxPlayers + 1> bid_sum{}, bid_count{};
        if (view.at("phase") == "offerings" && view.at("bids").is_object()) {
            for (const auto& [god, bid] : view.at("bids").items()) {
                const int who = bid.at("player").get<int>();
                if (god == "apollo" || who < 1 || who > static_cast<int>(kMaxPlayers)) continue;
                bid_sum[who] += bid.at("amount").get<int>();
                ++bid_count[who];
            }
        }
        json players = json::array();
        for (const json& p : view.at("players")) {
            const auto id = static_cast<PlayerId>(p.at("id").get<int>());
            const json& g = p.at("gold");
            const int owed = bid_count[id] == 0 ? 0 : std::max(bid_count[id], bid_sum[id] - p.at("priests").get<int>());
            const int coins = id == seat && !g.is_null() ? g.get<int>() : std::max<int>(gold.gold(id), owed);
            players.push_back(json::array({coins, p.at("priests"), p.at("philosophers")}));
        }
        s["players"] = players;
        s["island_owner"] = view.at("island_owner");
        s["buildings"] = view.at("buildings");
        s["extra_prosperity"] = pairs(view.at("extra_prosperity"));

        json troops = json::array();
        for (const json& e : pairs(view.at("troops"))) {
            troops.push_back(json::array({e.at(0), e.at(1).at(0), e.at(1).at(1)}));
        }
        s["troops"] = troops;
        json fleets = json::array();
        for (const json& e : pairs(view.at("fleets"))) {
            fleets.push_back(json::array({e.at(0).at(0), e.at(0).at(1), e.at(1).at(0), e.at(1).at(1)}));
        }
        s["fleets"] = fleets;
        s["turn_order"] = view.at("turn_order");
        s["creature_track"] = view.at("creature_track");
        s["creature_discard"] = view.at("creature_discard");
        s["gods_visible"] = view.at("gods_visible");

        // Pioche : les créatures qui ne sont ni sur la piste, ni défaussées, ni en figurine.
        std::array<bool, kCreatureCount> seen{};
        const auto mark = [&](const json& name) {
            if (name.is_null()) return;
            const auto c = creature_from_string(name.get<std::string>());
            if (c && static_cast<std::size_t>(*c) < kCreatureCount) seen[static_cast<std::size_t>(*c)] = true;
        };
        for (const json& c : view.at("creature_track")) mark(c);
        for (const json& c : view.at("creature_discard")) mark(c);
        for (const json& f : view.at("figurines")) mark(f.at("creature"));
        std::vector<Creature> pool;
        for (std::size_t i = 0; i < kCreatureCount; ++i) {
            if (!seen[i]) pool.push_back(static_cast<Creature>(i));
        }
        shuffle(rng, std::span<Creature>(pool));
        const std::size_t draw_count = std::min<std::size_t>(view.at("creature_draw").get<std::size_t>(), pool.size());
        json draw = json::array();
        for (std::size_t i = 0; i < draw_count; ++i) draw.push_back(std::string(to_string(pool[i])));
        s["creature_draw"] = draw;

        // Dieux cachés : les grands dieux absents de la piste visible.
        std::vector<God> hidden;
        for (const God g : kMainGods) {
            const bool visible = std::ranges::any_of(view.at("gods_visible"),
                                                     [&](const json& v) { return v.get<std::string>() == to_string(g); });
            if (!visible) hidden.push_back(g);
        }
        shuffle(rng, std::span<God>(hidden));
        const std::size_t hidden_count = std::min<std::size_t>(view.at("gods_hidden").get<std::size_t>(), hidden.size());
        json gods_hidden = json::array();
        for (std::size_t i = 0; i < hidden_count; ++i) gods_hidden.push_back(std::string(to_string(hidden[i])));
        s["gods_hidden"] = gods_hidden;

        json bids = json::array();
        if (view.at("bids").is_object()) {
            for (const auto& [god, bid] : view.at("bids").items()) {
                bids.push_back(json::array({god, bid.at("player"), bid.at("amount")}));
            }
        }
        s["bids"] = bids;
        s["apollo_order"] = view.at("apollo_order");
        s["bid_cursor"] = view.at("bid_cursor");
        s["displaced"] = view.at("displaced");
        s["action_order"] = view.at("action_order");
        s["action_cursor"] = view.at("action_cursor");
        // Réductions de Temple : par joueur et par cycle depuis la 1.0.4 (players[i].temples_used ; le
        // compteur du tour reste alors à 0), par tour pour les règles d'avant (turn.temple_discount_used).
        const json& turn = view.at("turn");
        if (board.rules.temple_once_per_cycle) {
            s["turn"] = json::array({turn.at("recruited"), 0});
            json used = json::array();
            bool any = false;
            for (const json& p : view.at("players")) {
                const int x = p.value("temples_used", 0);
                used.push_back(x);
                any = any || x != 0;
            }
            if (any) s["temples_used"] = used;
        } else {
            s["turn"] = json::array({turn.at("recruited"), turn.at("temple_discount_used")});
        }

        const json& battle = view.at("battle");
        s["battle"] = battle.is_null()
                          ? json(nullptr)
                          : json::array({battle.at("kind"), battle.at("where"), battle.at("attacker"),
                                         battle.at("attackers"), battle.at("defender"), battle.at("deciding")});
        json figurines = json::array();
        for (const json& f : view.at("figurines")) {
            figurines.push_back(json::array({f.at("creature"), f.at("player"), f.at("island")}));
        }
        s["figurines"] = figurines;
        s["kraken"] = view.at("kraken");
        s["winners"] = view.at("winners");
        if (const auto due = view.find("pending_metropolis");
            due != view.end() && due->is_number_integer() && due->get<int>() != 0) {
            s["pending_metropolis"] = *due;  // Métropole à fonder après une conquête
        }
        return state_from_snapshot(board, s);
    } catch (const json::exception& error) {
        return std::unexpected(std::string("vue mal formée : ") + error.what());
    }
}

}  // namespace iraklia::bots
