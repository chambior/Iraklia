#include "lobby.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <random>

#include "iraklia/engine.hpp"
#include "iraklia/error.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/sink.hpp"
#include "log.hpp"
#include "maps.hpp"
#include "text.hpp"

namespace iraklia::server {

namespace {

constexpr const char* kLog = "iraklia.lobby";
constexpr std::size_t kMaxName = 24;
// Colours of seats 1 to 5 until a player picks one (client/src/board_view.cpp, player_color).
constexpr std::array<const char*, 5> kSeatColors{"#8a40c8", "#ecc828", "#3c6edc", "#d23737", "#3caa50"};
constexpr double kMinColorDistance = 90;  // RGB: two players must be told apart

std::uint64_t random64() {
    std::random_device source;  // the system's generator
    return (static_cast<std::uint64_t>(source()) << 32) | source();
}

std::string new_token() {
    std::string bytes;
    for (int i = 0; i < 2; ++i)
        for (std::uint64_t v = random64(), k = 0; k < 8; ++k, v >>= 8) bytes += static_cast<char>(v & 0xFF);
    return hex(bytes);
}

/// Comparison whose duration does not depend on where the texts differ.
bool same_secret(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned>(static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]));
    return diff == 0;
}

bool hex_color(const std::string& c) {
    return c.size() == 7 && c[0] == '#' && c.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

double distance(const std::string& a, const std::string& b) {
    double sum = 0;
    for (std::size_t i = 1; i < 7; i += 2) {
        const double d = std::stoi(a.substr(i, 2), nullptr, 16) - std::stoi(b.substr(i, 2), nullptr, 16);
        sum += d * d;
    }
    return std::sqrt(sum);
}

const Board& board_for(int players) {
    static std::map<int, Board> boards;
    const auto known = boards.find(players);
    if (known != boards.end()) return known->second;
    auto board = board_from_json(json::parse(map_files().at(players)));
    if (!board) throw std::runtime_error("carte : " + board.error());
    return boards.emplace(players, *std::move(board)).first->second;
}

CodedError no_map(const json& players) {
    return CodedError("pas de carte pour " + players.dump() + " joueurs", "board.no_map", {{"players", players}});
}

bool has_map(const json& players) {
    return players.is_number_integer() && std::ranges::any_of(map_files(), [&](const auto& m) { return players == json(m.first); });
}

/// Complete rules, checked by the core (missing fields: official rules).
json normalize_rules(const json& rules) {
    const auto complete = rules_from_json(rules);
    if (!complete) throw LobbyError("règles invalides : " + complete.error(), "lobby.invalid_rules", {{"detail", complete.error()}});
    return rules_to_json(*complete);
}

json events_json(const Board& board, const EventLog& log) {
    json out = json::array();
    for (const Event& e : log.events) out.push_back(event_to_json(board, e));
    return out;
}

bool is(const json& object, const char* key, const char* value) {
    const auto it = object.find(key);
    return it != object.end() && *it == value;
}

/// What an irreversible move revealed, for the client's `Revenir après …` button.
std::string wall(const json& events) {
    const auto any = [&](auto test) { return std::ranges::any_of(events, test); };
    if (any([](const json& e) { return is(e, "_", "BattleStarted") || is(e, "_", "AssaultResolved"); })) return "dice";
    if (any([](const json& e) { return is(e, "_", "CreatureEffect") && is(e, "creature", "griffin"); })) return "griffin";
    if (any([](const json& e) { return is(e, "_", "TrackReplaced") && e.contains("drawn") && !e["drawn"].is_null(); })) return "draw";
    return "decision";
}

/// Adds the Kraken's dive hex and path, taken from the action, to the events sent out (not to the log).
json with_kraken_path(json events, const json& action) {
    const json* effect = action.contains("effect") ? &action["effect"] : nullptr;
    while (effect && effect->is_object() && is(*effect, "_", "ChimeraEffect")) effect = effect->contains("effect") ? &(*effect)["effect"] : nullptr;
    if (!effect || !effect->is_object() || !is(*effect, "_", "KrakenEffect")) return events;
    for (json& e : events)
        if (is(e, "_", "CreatureEffect") && is(e, "creature", "kraken")) {
            e["start"] = effect->contains("start") ? (*effect)["start"] : json(nullptr);
            e["path"] = effect->contains("path") ? (*effect)["path"] : json::array();
        }
    return events;
}

}  // namespace

json load_map(const json& players) {
    if (!has_map(players)) throw no_map(players);
    return json::parse(map_files().at(players.get<int>()));
}

Room::Room(std::string id, const json& players, std::optional<std::uint64_t> seed, Recorder recorder, const std::optional<json>& rules)
    : id_(std::move(id)), recorder_(std::move(recorder)), last_active_(now()) {
    const bool good = !id_.empty() && id_.size() <= 32 && std::ranges::all_of(id_, [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
    if (!good) throw LobbyError("nom de salon invalide (1 à 32 caractères : lettres, chiffres, - _)", "lobby.bad_room_name");
    if (!has_map(players)) {
        const auto e = no_map(players);
        throw LobbyError(e.what(), e.code, e.args);
    }
    rules_ = normalize_rules(rules.value_or(json::object()));
    seats_.resize(players.get<std::size_t>());
    seed_ = seed ? *seed : random64();
}

bool Room::finished() const { return game_ && game_->state.phase == Phase::finished; }
bool Room::full() const { return std::ranges::all_of(seats_, [](const auto& s) { return s.has_value(); }); }
bool Room::idle(double now) const { return finished() || now - last_active_ > (started() ? kIdleHoursStarted : kIdleHoursWaiting) * 3600; }

json Room::names() const {
    json out = json::array();
    for (const auto& s : seats_) out.push_back(s ? json(s->name) : json(nullptr));
    return out;
}

json Room::colors() const {
    json out = json::array();
    for (const auto& s : seats_) out.push_back(s && s->color ? json::array({*s->color, s->backdrop}) : json(nullptr));
    return out;
}

std::string Room::color_of(int seat) const {
    const auto& s = seats_[static_cast<std::size_t>(seat - 1)];
    return s && s->color ? *s->color : kSeatColors[static_cast<std::size_t>(seat - 1) % kSeatColors.size()];
}

void Room::set_color(int seat, const std::string& color, const std::string& backdrop) {
    if (backdrop != "dark" && backdrop != "light") throw LobbyError("fond des pions : « dark » ou « light »", "lobby.bad_backdrop");
    if (!color.empty() && !hex_color(color)) throw LobbyError("couleur attendue au format #rrggbb", "lobby.bad_color");
    auto& mine = seats_[static_cast<std::size_t>(seat - 1)];
    if (!mine) throw LobbyError("place libre", "lobby.free_seat");
    const auto wanted = color.empty() ? std::string(kSeatColors[static_cast<std::size_t>(seat - 1) % kSeatColors.size()]) : lower(color);
    for (int other = 1; other <= players(); ++other) {  // free seats included: their seat colour
        if (other == seat || distance(wanted, color_of(other)) >= kMinColorDistance) continue;
        const auto& taken = seats_[static_cast<std::size_t>(other - 1)];
        if (!taken)
            throw LobbyError("couleur trop proche de celle de la place " + std::to_string(other) + " (libre)", "lobby.color_too_close_free_seat", {{"seat", other}});
        throw LobbyError("couleur trop proche de celle de " + taken->name, "lobby.color_too_close", {{"name", taken->name}});
    }
    if (color.empty()) mine->color.reset();
    else mine->color = lower(color);
    mine->backdrop = backdrop;
    record("color", {{"seat", seat}, {"color", mine->color ? json(*mine->color) : json(nullptr)}, {"backdrop", backdrop}});
}

Room::Seated Room::join(const std::string& given, const std::optional<std::string>& token) {
    if (token) {
        for (std::size_t i = 0; i < seats_.size(); ++i)
            if (seats_[i] && same_secret(seats_[i]->token, *token)) return {static_cast<int>(i) + 1, seats_[i]->token};
        throw LobbyError("jeton inconnu pour ce salon", "lobby.unknown_token");
    }
    const auto name = strip(given);
    if (name.empty() || length(name) > kMaxName)
        throw LobbyError("le nom doit faire 1 à " + std::to_string(kMaxName) + " caractères", "lobby.bad_name", {{"max", kMaxName}});
    if (started()) throw LobbyError("la partie a déjà commencé", "lobby.already_started");
    if (std::ranges::any_of(seats_, [&](const auto& s) { return s && s->name == name; })) throw LobbyError("ce nom est déjà pris dans le salon", "lobby.name_taken");
    for (std::size_t i = 0; i < seats_.size(); ++i) {
        if (seats_[i]) continue;
        seats_[i] = Seat{name, new_token(), std::nullopt, "dark"};
        const int seat = static_cast<int>(i) + 1;
        // the token lets the game resume after a restart: the log stays private
        record("join", {{"players", players()}, {"rules", rules_}, {"seat", seat}, {"name", name}, {"token", seats_[i]->token}});
        return {seat, seats_[i]->token};
    }
    throw LobbyError("salon complet", "lobby.full");
}

json Room::begin_game() {
    auto board = std::make_shared<Board>(board_for(players()));
    const auto rules = rules_from_json(rules_);
    if (!rules) throw std::runtime_error(rules.error());
    board->rules = *rules;
    Pcg32Rng rng(seed_);
    EventLog log;
    auto state = new_game(*board, rng, log);
    if (!state) throw std::runtime_error(std::string(message(state.error())));
    auto events = events_json(*board, log);
    game_ = std::make_unique<Game>(Game{std::move(board), *state, rng});
    return events;
}

json Room::start() {
    if (started()) throw LobbyError("la partie a déjà commencé", "lobby.already_started");
    if (!full()) throw LobbyError("il manque des joueurs", "lobby.missing_players");
    auto events = begin_game();
    json bots = json::array();
    for (const auto& s : seats_) bots.push_back(s->name.starts_with("robot"));
    record("start", {{"players", players()}, {"rules", rules_}, {"names", names()}, {"bots", bots}, {"seed", seed_}, {"rng", "pcg32"}, {"events", events}});
    return events;
}

json Room::view(int seat) const {
    json out = state_view(*game_->board, game_->state, static_cast<PlayerId>(seat));
    out["undo"] = undo_.size();
    out["undo_after"] = undo_after_ ? json(*undo_after_) : json(nullptr);
    return out;
}

Room::Played Room::play(const json& data) {
    const auto invalid = [](const std::string& why) { return LobbyError("action invalide : " + why, "lobby.invalid_action", {{"detail", why}}); };
    const auto action = action_from_json(*game_->board, data);
    if (!action) throw invalid(action.error());
    const Pcg32Rng rng_before = game_->rng;
    const State before = game_->state;
    EventLog log;
    if (const ErrorCode error = apply(*game_->board, game_->state, *action, game_->rng, log); error != ErrorCode::ok) {
        game_->rng = rng_before;  // a refusal consumes no draw
        throw LobbyError("action refusée : " + std::string(message(error)), "engine." + std::string(code_name(error)));
    }
    const auto step = undo_step(before, static_cast<PlayerId>(data.value("player", 0)), log.events, game_->state);
    return {events_json(*game_->board, log), step};
}

json Room::act(int player, const json& action) {
    if (!game_) throw LobbyError("la partie n'a pas commencé", "lobby.not_started");
    const bool binary = has_binary(action);
    const auto rejected = [&](const std::string& reason) {
        record("rejected", {{"player", player}, {"action", binary ? json(repr(action)) : action}, {"reason", reason}});
    };
    if (const auto p = action.find("player"); p == action.end() || *p != json(player)) {
        rejected("pas son numéro de joueur");
        throw LobbyError("cette action ne vous appartient pas", "lobby.not_your_action");
    }
    if (binary) {
        const std::string why = "Object of type bytes is not JSON serializable";
        rejected(why);
        throw LobbyError("action illisible : " + why, "lobby.unreadable_action", {{"detail", why}});
    }
    const State before = game_->state;
    Played played;
    try {
        played = play(action);
    } catch (const LobbyError& e) {
        const std::string what = e.what();
        if (e.code == "lobby.invalid_action") rejected("mal formée : " + e.args.at("detail").get<std::string>());
        else rejected(what.substr(std::string("action refusée : ").size()));
        throw;
    }
    record("action", {{"player", player}, {"action", action}, {"events", played.events}});
    track_undo(before, action, played.step, played.events);
    return with_kraken_path(std::move(played.events), action);
}

void Room::track_undo(const State& before, const json& action, UndoStep step, const json& events) {
    if (step == UndoStep::reversible) {
        undo_.push_back({before, action, seq_});
        return;
    }
    undo_.clear();  // irreversible, next god, or outside a god turn: no going back past this
    undo_after_.reset();
    if (step == UndoStep::irreversible) undo_after_ = wall(events);
}

json Room::undo(int player, bool all) {
    if (!game_) throw LobbyError("la partie n'a pas commencé", "lobby.not_started");
    const auto rejected = [&](const char* reason) { record("rejected", {{"player", player}, {"action", {{"_", "Undo"}}}, {"reason", reason}}); };
    if (game_->state.phase != Phase::actions || current_player(game_->state) != static_cast<PlayerId>(player)) {
        rejected("pas son tour");
        throw LobbyError("vous ne pouvez annuler que pendant votre tour de dieu", "lobby.undo_not_your_turn");
    }
    if (undo_.empty()) {
        rejected("rien à annuler");
        throw LobbyError("rien à annuler", "lobby.nothing_to_undo");
    }
    auto events = rewind(player, all ? undo_.size() : 1, all);
    record("undo", {{"player", player}, {"all", all}, {"undone", events[0]["actions"]}, {"cycle", game_->state.cycle},
                    {"state", snapshot(*game_->board, game_->state)}, {"events", events}});
    return events;
}

json Room::rewind(int player, std::size_t count, bool all) {
    const auto first = undo_.size() - count;
    json actions = json::array();
    for (auto i = undo_.size(); i-- > first;) actions.push_back({{"seq", undo_[i].seq}, {"action", undo_[i].action}});
    game_->state = undo_[first].state;  // randomness carries on: it is not saved
    undo_.erase(undo_.begin() + static_cast<std::ptrdiff_t>(first), undo_.end());
    return json::array({{{"_", "TurnRewound"}, {"player", player}, {"all", all}, {"undone", count}, {"remaining", undo_.size()}, {"actions", actions}}});
}

void Room::record(const std::string& kind, Fields fields) {
    last_active_ = now();
    if (!recorder_) return;
    ++seq_;
    Fields line{{"seq", seq_}, {"t", std::round(last_active_ * 1000) / 1000}, {"room", id_}, {"kind", kind}};
    line.insert(line.end(), std::make_move_iterator(fields.begin()), std::make_move_iterator(fields.end()));
    recorder_(line);
}

std::shared_ptr<Room> Room::restore(const std::vector<json>& entries, Recorder recorder) {
    std::vector<const json*> joins;
    const json* start = nullptr;
    std::int64_t last = 0;
    for (const json& e : entries) {
        if (is(e, "kind", "join")) joins.push_back(&e);
        if (!start && is(e, "kind", "start")) start = &e;
        last = std::max(last, e.value("seq", std::int64_t{0}));
    }
    if (!start && joins.empty()) return nullptr;
    if (start && !is(*start, "rng", "pcg32")) return nullptr;  // from the old Python engine
    const json& noted = start ? *start : *joins[0];
    const json& players = noted.at("players");
    std::optional<std::uint64_t> seed;
    if (start) seed = start->at("seed").get<std::uint64_t>();
    // a log from before 1.0.3 has no rules: those of 1.0.2, to replay the game identically
    const json rules = noted.contains("rules") ? noted["rules"] : json{{"version", "1.0.2"}};
    const auto name = entries[0].at("room").get<std::string>();
    auto room = std::make_shared<Room>(name, players, seed, Recorder{}, rules);

    const auto seat_of = [&](const json& e) -> std::optional<Seat>& { return room->seats_.at(e.at("seat").get<std::size_t>() - 1); };
    for (const json* e : joins) seat_of(*e) = Seat{e->at("name").get<std::string>(), e->at("token").get<std::string>(), std::nullopt, "dark"};
    if (start && !room->full()) return nullptr;  // log from before tokens: no seat to take back
    for (const json& e : entries)
        if (is(e, "kind", "color"))
            if (auto& seat = seat_of(e)) {
                seat->color.reset();
                if (e.contains("color") && e["color"].is_string() && hex_color(e["color"].get<std::string>())) seat->color = e["color"].get<std::string>();
                seat->backdrop = e.value("backdrop", std::string("dark"));
            }

    if (start) {
        const auto refuse = [&](const std::string& why) {
            log(Level::warning, kLog, "journal non repris : " + name + " (" + why + ")");
            return nullptr;
        };
        const auto events = room->begin_game();
        if (start->contains("events") && events != (*start)["events"]) return refuse("la mise en place ne redonne pas les mêmes événements, moteur changé ?");
        for (const json& e : entries) {
            const auto number = std::to_string(e.value("seq", std::int64_t{0}));
            if (is(e, "kind", "action")) {
                const State before = room->game_->state;
                const auto played = room->play(e.at("action"));
                // An engine whose rules changed may accept the move but derive something else from it.
                if (e.contains("events") && played.events != e["events"])
                    return refuse("le coup n° " + number + " ne redonne pas les mêmes événements, moteur changé ?");
                room->seq_ = e.value("seq", std::int64_t{0});
                room->track_undo(before, e.at("action"), played.step, played.events);
            } else if (is(e, "kind", "undo")) {
                // Undone moves stayed in the log (randomness advanced during them): replayed, then undone.
                const auto count = e.contains("undone") ? e["undone"].size() : 0;
                if (count < 1 || count > room->undo_.size()) return refuse("l'annulation n° " + number + " ne correspond à aucun coup");
                room->rewind(e.at("player").get<int>(), count, e.value("all", false));
                if (e.contains("state") && snapshot(*room->game_->board, room->game_->state) != e["state"])
                    return refuse("l'annulation n° " + number + " ne redonne pas le même état");
            }
        }
        room->undo_.clear();  // the stack lives in memory: empty after a resume
        if (room->game_->state.phase == Phase::actions) room->undo_after_ = "resume";
    }
    room->seq_ = last;
    room->recorder_ = std::move(recorder);
    room->last_active_ = timestamp(entries.back());
    return room;
}

int Lobby::restore(std::vector<Resumable> logs) {
    std::ranges::stable_sort(logs, std::greater{}, [](const Resumable& r) { return r.entries.empty() ? 0.0 : timestamp(r.entries.back()); });
    if (logs.size() > kMaxRooms) {
        log(Level::warning, kLog, std::to_string(logs.size() - kMaxRooms) + " journaux en trop ignorés (MAX_ROOMS)");
        logs.resize(kMaxRooms);
    }
    int count = 0;
    for (auto& r : logs) {
        try {
            if (auto room = Room::restore(r.entries, std::move(r.recorder))) {
                rooms_.push_back(std::move(room));
                ++count;
            }
        } catch (const std::exception& e) {  // a damaged log must not stop the server from starting
            const auto room = !r.entries.empty() && r.entries[0].contains("room") ? r.entries[0]["room"].dump() : "?";
            log(Level::error, kLog, "journal non repris : " + room + " : " + e.what());
        }
    }
    return count;
}

int Lobby::purge(double now) {
    const auto count = std::erase_if(rooms_, [&](const auto& r) { return r->idle(now) && !in_use(*r); });
    if (count > 0) log(Level::info, kLog, "salons oubliés (terminés ou inactifs) : " + std::to_string(count));
    return static_cast<int>(count);
}

std::shared_ptr<Room> Lobby::room(const std::string& id, const json& players, const std::optional<json>& rules) {
    for (const auto& r : rooms_)
        if (r->id() == id) return r;
    if (rooms_.size() >= kMaxRooms) purge(now());
    if (rooms_.size() >= kMaxRooms) throw LobbyError("trop de salons ouverts", "lobby.too_many_rooms");
    auto created = std::make_shared<Room>(id, players, std::nullopt, recorder_for_ ? recorder_for_(id) : Recorder{}, rules);
    rooms_.push_back(created);
    return created;
}

}  // namespace iraklia::server
