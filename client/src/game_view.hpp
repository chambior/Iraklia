// État de partie tel que le serveur l'envoie (miroir de server/src/iraklia/serial.py `state_view`).
// Les dictionnaires à clés non textuelles arrivent sous forme de listes de paires [clé, valeur].
#pragma once
#include "board.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace iraklia {

struct PlayerInfo {
    int id = 0;
    std::optional<int> gold;  // nil pour les autres joueurs
    int priests = 0;
    int philosophers = 0;
    int temples_used = 0;  // réductions de Temple utilisées ce cycle (1.0.4 ; absent avant : 0)
};

struct BidInfo { int player = 0; int amount = 0; };
struct Figurine { std::string creature; int player = 0; int island = 0; };

struct BattleInfo {
    std::string kind;  // "sea" ou "land"
    std::optional<Hex> sea_where;  // combat naval
    int island = 0;                // combat terrestre
    int attacker = 0, attackers = 0, defender = 0;
    std::optional<int> deciding;  // joueur qui doit choisir : retraite ou tenir bon
};

// Règles de la partie, reçues avec joined et lobby (voir Rules dans core/include/iraklia/board.hpp et
// docs/rules.md §8). Un serveur d'avant la 1.0.3 n'en envoie pas : ce sont alors les règles 1.0.2.
struct RoomRules {
    int priests = 0, philosophers = 0;  // 0 : pas de limite (1.0.9) ; un serveur plus ancien envoie 18 et 17
    int bid_cap = 0;                      // 0 : pas de plafond
    bool chimera_reshuffle = true;
    bool fleet_pickup = true;
    bool zephyr_jump = false;               // Zéphyr : un seul déplacement jusqu'à 10 cases
    bool polyphemus_blocks_passage = true;  // le rivage d'un Polyphème ne se traverse pas
    bool figurines_coexist = false;         // variante : deux figurines sur une île restent toutes les deux
    bool last_island_proof = false;         // 1.0.4 : preuve de fin de partie pour prendre une dernière île
    bool shuffle_starts = false;            // 1.0.9 : départs de la carte tirés au sort entre les sièges

    static RoomRules from_json(const nlohmann::json& j) {
        RoomRules r;
        if (!j.is_object() || j.empty()) {  // serveur 1.0.2 : offrande plafonnée à 20, rivage traversable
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
        r.last_island_proof = j.value("last_island_proof", r.last_island_proof);  // absent avant la 1.0.4
        r.shuffle_starts = j.value("shuffle_starts", r.shuffle_starts);            // absent avant la 1.0.9
        return r;
    }
    // Variantes en vigueur, une ligne chacune (rien : règles officielles).
    std::vector<std::string> variants() const {
        std::vector<std::string> out;
        if (bid_cap != 0) out.push_back("offrande plafonnée à " + std::to_string(bid_cap));
        if (priests != 0 || philosophers != 0)
            out.push_back("matériel : " + (priests ? std::to_string(priests) : std::string("sans limite de")) + " Prêtres, " +
                          (philosophers ? std::to_string(philosophers) : std::string("sans limite de")) + " Philosophes");
        if (zephyr_jump) out.push_back("Zéphyr : un seul déplacement jusqu'à 10 cases");
        if (!chimera_reshuffle) out.push_back("Chimère sans remélange");
        if (!fleet_pickup) out.push_back("pas de ramassage de navires");
        if (!polyphemus_blocks_passage) out.push_back("rivage d'un Polyphème traversable");
        if (figurines_coexist) out.push_back("figurines cumulables sur une île");
        return out;
    }
};

struct GameView {
    RoomRules rules;  // pas dans l'état envoyé : réglé par le client depuis joined / lobby
    int cycle = 0;
    std::string phase;  // "offerings", "actions" ou "finished"
    std::vector<PlayerInfo> players;
    std::map<int, int> island_owner;
    std::map<int, std::vector<std::optional<std::string>>> buildings;
    std::map<int, int> extra_prosperity;
    std::map<Hex, std::pair<int, int>> fleets;  // case -> (joueur, nombre)
    std::map<int, std::pair<int, int>> troops;  // île -> (joueur, nombre)
    std::vector<std::optional<std::string>> creature_track;
    int creature_draw = 0;
    std::vector<std::string> creature_discard;
    std::vector<std::string> gods_visible;
    std::map<std::string, BidInfo> bids;
    std::vector<int> turn_order;
    int bid_cursor = 0;
    std::optional<std::pair<int, std::string>> displaced;  // (joueur délogé, dieu perdu)
    int displaced_amount = 0;                              // sa mise, laissée en place en attendant
    std::vector<std::pair<int, std::string>> action_order;
    int action_cursor = 0;
    std::vector<int> apollo_order;
    std::optional<BattleInfo> battle;
    std::vector<Figurine> figurines;
    std::optional<Hex> kraken;
    std::vector<int> winners;
    int pending_metropolis = 0;  // joueur qui doit fonder une Métropole après une conquête (0 : personne)
    int pending_clear_track = 0;  // dernière île prise : joueur qui doit acheter les créatures restantes (0 : personne)
    int turn_temple_used = 0;  // réductions de Temple déjà consommées ce tour
    int turn_recruited = 0;  // unités du dieu déjà recrutées ce tour (le prix monte à chaque unité)
    int undo = 0;  // coups que le joueur qui agit peut encore annuler (serveur 1.0.5 ; 0 avant)
    std::string undo_after;  // ce qui a fermé l'annulation : griffin, dice, draw, decision, resume ; vide : début du dieu

    const PlayerInfo* player(int id) const {
        for (const auto& p : players) if (p.id == id) return &p;
        return nullptr;
    }
    // Joueur qui doit miser (phase des offrandes), s'il y en a un.
    std::optional<int> bidder() const {
        if (phase != "offerings") return std::nullopt;
        if (displaced) return displaced->first;
        if (bid_cursor < 0 || bid_cursor >= static_cast<int>(turn_order.size())) return std::nullopt;
        return turn_order[static_cast<std::size_t>(bid_cursor)];
    }
    // Joueur qui doit agir (phase d'actions) : celui qui tranche un combat, sinon le joueur du dieu.
    std::optional<int> actor() const {
        if (phase != "actions") return std::nullopt;
        if (battle && battle->deciding) return battle->deciding;
        if (action_cursor < 0 || action_cursor >= static_cast<int>(action_order.size()))
            return std::nullopt;
        return action_order[static_cast<std::size_t>(action_cursor)].first;
    }
    // Dieu du joueur qui agit.
    std::optional<std::string> acting_god() const {
        if (phase != "actions" || action_cursor < 0 ||
            action_cursor >= static_cast<int>(action_order.size()))
            return std::nullopt;
        return action_order[static_cast<std::size_t>(action_cursor)].second;
    }
    // Nombre d'îles du joueur.
    int islands_of(int seat) const {
        int n = 0;
        for (const auto& [island, owner] : island_owner) n += owner == seat ? 1 : 0;
        return n;
    }
    // Le joueur qui agit pose-t-il la corne d'abondance ? Seul le premier pion d'Apollon du cycle la
    // pose, et seulement s'il a une île (sans île, il termine son tour sans en désigner : moteur, EndTurn).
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

// Lève une exception (nlohmann::json::exception ou std::runtime_error) si l'état est mal formé.
inline GameView game_view_from_json(const nlohmann::json& j) {
    using detail::each_pair;
    using detail::hex_of;
    GameView v;
    v.cycle = j.at("cycle").get<int>();
    v.phase = j.at("phase").get<std::string>();
    if (v.phase != "offerings" && v.phase != "actions" && v.phase != "finished")
        throw std::runtime_error("phase inconnue : " + v.phase);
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
