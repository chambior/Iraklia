#include "iraklia/bots/bot.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <limits>
#include <vector>

#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/offerings.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

namespace {

#ifdef _MSC_VER
#pragma warning(disable : 4324)  // `State` is aligned: the padding of our local structs is intended
#endif

/// A random legal move, but preferably something other than ending the turn (otherwise games go
/// nowhere: the bot would almost always pass before having played).
class RandomBot final : public Bot {
public:
    Action choose(const Board& board, const State& state, Pcg32Rng& rng) override {
        legal_actions(board, state, *list_);
        busy_.clear();
        for (const Action& action : *list_) {
            if (action.kind() != ActionKind::end_turn) busy_.push_back(&action);
        }
        const bool pass = busy_.empty() || rng.below(100) < 7;
        if (pass) return (*list_)[rng.below(static_cast<std::uint32_t>(list_->size()))];
        return *busy_[rng.below(static_cast<std::uint32_t>(busy_.size()))];
    }
    std::string_view name() const noexcept override { return "random"; }

private:
    std::unique_ptr<ActionList> list_ = std::make_unique<ActionList>();
    std::vector<const Action*> busy_;
};

/// Plays the move that most improves the position's evaluation (one move ahead, dice rolled at
/// random). Ends its turn when no move improves the position any more.
class HeuristicBot : public Bot {
public:
    explicit HeuristicBot(const Weights& weights) : weights_(weights) {}
    Action choose(const Board& board, const State& state, Pcg32Rng& rng) override {
        legal_actions(board, state, *list_);
        if (list_->size() == 1) return (*list_)[0];
        const PlayerId me = current_player(state);
        if (state.phase == Phase::offerings) return choose_bid(board, state, me, rng);
        if (state.battle.kind != BattleKind::none) return choose_in_battle(board, state, me);
        return choose_move(board, state, me, rng);
    }
    std::string_view name() const noexcept override { return "heuristic"; }

protected:
    Weights weights_;
    std::unique_ptr<ActionList> list_ = std::make_unique<ActionList>();

    /// The move to play outside offerings and battles; `list_` holds the legal moves.
    virtual Action choose_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        return best_single_move(board, state, me, rng);
    }

    /// Roughly what to expect from each god: the most valuable is Athena (Metropolises).
    static double god_value(const State& state, PlayerId me, God god) {
        switch (god) {
            case God::apollo: {
                unsigned islands = 0;
                for (const IslandId island : kIslands) islands += state.island_owner[island] == me ? 1U : 0U;
                return islands <= 1 ? 5.0 : 2.0;  // 4 gold instead of 1 for a player with a single island
            }
            case God::poseidon: return 3.0;
            case God::ares: return 4.0;
            case God::zeus: return 3.0;
            case God::athena: return 5.0;
        }
        return 0.0;
    }
    static constexpr std::array<IslandId, 15> kIslands{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

    Action choose_bid(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        double best = -std::numeric_limits<double>::infinity();
        std::vector<const Action*> ties;
        for (const Action& action : *list_) {
            const auto bid = action.get<PlaceBid>();
            const double value = weights_.smart_bids > 0.5
                                     ? bid_score(board, state, bid, weights_)
                                     : god_value(state, me, bid.god) - 0.7 * bid.amount;
            if (value > best + 1e-9) {
                best = value;
                ties.clear();
            }
            if (value >= best - 1e-9) ties.push_back(&action);
        }
        return *ties[rng.below(static_cast<std::uint32_t>(ties.size()))];
    }

    /// Stands when at least as numerous as the opponent; otherwise retreats if possible.
    Action choose_in_battle(const Board&, const State& state, PlayerId me) {
        const Battle& fight = state.battle;
        const UnitStack defending = fight.kind == BattleKind::sea ? state.fleets[fight.where] : state.troops[fight.where];
        unsigned defenders = defending.owner() == fight.defender ? defending.count() : 0U;
        if (fight.kind == BattleKind::land) defenders += minotaur_units(state, fight.where, fight.defender);
        const unsigned mine = me == fight.attacker ? fight.attackers : defenders;
        const unsigned theirs = me == fight.attacker ? defenders : fight.attackers;
        if (mine < theirs) {
            for (const Action& action : *list_) {
                if (action.kind() == ActionKind::retreat) return action;
            }
        }
        for (const Action& action : *list_) {
            if (action.kind() == ActionKind::stand) return action;
        }
        return (*list_)[0];
    }

    double value_after(const Board& board, const State& state, PlayerId me, const Action& action, std::uint64_t dice_seed,
                       bool& legal) const {
        State next = state;
        Pcg32Rng dice(dice_seed);
        NullSink sink;
        legal = apply(board, next, action, dice, sink) == ErrorCode::ok;
        return legal ? advantage(evaluate(board, next, weights_), me, state.player_count) : 0.0;
    }

    Action best_single_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        const std::uint64_t dice_seed = rng.next();
        const double now = advantage(evaluate(board, state, weights_), me, state.player_count);

        // Ending the turn: every variant is compared with the plainest one, because the end of a
        // round changes everyone's gold and would skew the comparison with `now`.
        const Action* plain_end = nullptr;
        for (const Action& action : *list_) {
            if (action.kind() == ActionKind::end_turn && action.get<EndTurn>().apollo_island == 0) plain_end = &action;
        }
        bool legal = false;
        const double end_base = plain_end ? value_after(board, state, me, *plain_end, dice_seed, legal) : 0.0;

        double best = 1e-9;  // a move must bring something to beat "end the turn"
        double best_end = 1e-9;
        std::vector<const Action*> ties, end_ties;
        for (const Action& action : *list_) {
            const double value = value_after(board, state, me, action, dice_seed, legal);
            if (!legal) continue;
            if (action.kind() == ActionKind::end_turn) {
                const double gain = value - end_base;
                if (gain > best_end + 1e-9) {
                    best_end = gain;
                    end_ties.clear();
                }
                if (gain >= best_end - 1e-9 && gain > 1e-9) end_ties.push_back(&action);
                continue;
            }
            const double gain = value - now;
            if (gain > best + 1e-9) {
                best = gain;
                ties.clear();
            }
            if (gain >= best - 1e-9 && gain > 1e-9) ties.push_back(&action);
        }
        if (!ties.empty()) return *ties[rng.below(static_cast<std::uint32_t>(ties.size()))];
        if (!end_ties.empty()) return *end_ties[rng.below(static_cast<std::uint32_t>(end_ties.size()))];
        if (plain_end) return *plain_end;
        return (*list_)[0];
    }
};

/// Beam search over the turn: explores sequences of the player's actions (up to `depth` actions,
/// keeping the `width` best positions at each step), judges them by the evaluation of the position
/// reached and plays the first action of the best sequence. Dice are rolled with the same seed for
/// every compared move. The search is redone at each action: after a battle, the planned sequence
/// has no reason to still be valid.
class BeamBot final : public HeuristicBot {
public:
    BeamBot(unsigned width, unsigned depth, unsigned finalists, const Weights& weights)
        : HeuristicBot(weights), width_(width), depth_(depth), finalists_(finalists), opponents_(weights) {}
    std::string_view name() const noexcept override { return finalists_ > 0 ? "look" : "beam"; }

protected:
    Action choose_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) override {
        const std::uint64_t seed = rng.next();
        const unsigned players = state.player_count;

        struct Node {
            State state;
            Action first;
            bool has_first = false;
        };
        struct Candidate {
            std::size_t parent;
            Action action;
            double score;
            std::uint64_t hash;
            bool done;
            std::size_t order;
        };
        std::vector<Node> beam;
        beam.push_back({state, (*list_)[0], false});

        // Ending the turn right away is always possible: it is the baseline to beat.
        double best_score = -std::numeric_limits<double>::infinity();
        Action best = (*list_)[0];
        std::vector<Candidate> candidates;
        std::vector<Node> next_beam;
        struct Finalist {
            State state;
            Action first;
            double score;
            std::uint64_t hash;
            bool done;
        };
        std::vector<Finalist> finals;  // sequence endings, for simulating the opponents' turns

        for (unsigned depth = 1; depth <= depth_ && !beam.empty(); ++depth) {
            candidates.clear();
            for (std::size_t index = 0; index < beam.size(); ++index) {
                const Node& node = beam[index];
                legal_actions(board, node.state, scratch_);
                for (const Action& action : scratch_) {
                    State next = node.state;
                    Pcg32Rng dice(seed);
                    NullSink sink;
                    if (apply(board, next, action, dice, sink) != ErrorCode::ok) continue;
                    const double score = advantage(evaluate(board, next, weights_), me, players);
                    const bool done = next.phase != Phase::actions || current_player(next) != me;
                    const std::uint64_t hash = hash_of(next);
                    candidates.push_back({index, action, score, hash, done, candidates.size()});
                    if (finalists_ > 0 && (done || depth == depth_)) {
                        finals.push_back({next, node.has_first ? node.first : action, score, hash, done});
                    }
                    // an extra move that brings nothing is not worth it: on equal score keep the shortest
                    const double adjusted = score - 1e-6 * static_cast<double>(depth);
                    if (adjusted > best_score) {
                        best_score = adjusted;
                        best = node.has_first ? node.first : action;
                    }
                }
            }
            if (candidates.empty()) break;
            std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
                return a.score != b.score ? a.score > b.score : a.order < b.order;
            });
            next_beam.clear();
            std::vector<std::uint64_t> seen;
            for (const Candidate& candidate : candidates) {
                if (next_beam.size() >= width_) break;
                if (candidate.done) continue;
                if (std::find(seen.begin(), seen.end(), candidate.hash) != seen.end()) continue;
                seen.push_back(candidate.hash);
                Node node{beam[candidate.parent].state, candidate.action, true};
                if (beam[candidate.parent].has_first) node.first = beam[candidate.parent].first;
                Pcg32Rng dice(seed);
                NullSink sink;
                (void)apply(board, node.state, candidate.action, dice, sink);
                next_beam.push_back(node);
            }
            beam.swap(next_beam);
        }
        if (finalists_ == 0 || finals.empty()) return best;
        return best_after_replies(board, me, seed, finals, rng);
    }

private:
    unsigned width_;
    unsigned depth_;
    unsigned finalists_;   // how many turn endings are followed up to our next turn (0: none)
    HeuristicBot opponents_;  // plays the others' turns (and our offerings) in the simulation
    ActionList scratch_;

    /// Takes the `finalists_` best sequence endings, ends our turn if needed, has the heuristic play
    /// the others until our next turn (offerings included), and judges the position at that
    /// moment: all finalists are compared at the same point of the game.
    template <typename Finalist>
    Action best_after_replies(const Board& board, PlayerId me, std::uint64_t seed, std::vector<Finalist>& finals,
                              Pcg32Rng& rng) {
        std::sort(finals.begin(), finals.end(), [](const Finalist& a, const Finalist& b) { return a.score > b.score; });
        std::vector<std::uint64_t> seen;
        double best_value = -std::numeric_limits<double>::infinity();
        Action best = finals[0].first;
        unsigned kept = 0;
        for (const Finalist& finalist : finals) {
            if (kept >= finalists_) break;
            if (std::find(seen.begin(), seen.end(), finalist.hash) != seen.end()) continue;
            seen.push_back(finalist.hash);
            ++kept;
            State after = finalist.state;
            Pcg32Rng dice(seed);
            NullSink sink;
            if (!finalist.done) {  // end of depth: end the turn
                legal_actions(board, after, scratch_);
                bool ended = false;
                for (const Action& action : scratch_) {
                    if (action.kind() != ActionKind::end_turn) continue;
                    ended = apply(board, after, action, dice, sink) == ErrorCode::ok;
                    break;
                }
                if (!ended) continue;
            }
            const double value = after_replies(board, after, me, dice, rng);
            if (value > best_value) {
                best_value = value;
                best = finalist.first;
            }
        }
        return best;
    }

    double after_replies(const Board& board, State state, PlayerId me, Pcg32Rng& dice, Pcg32Rng& rng) {
        NullSink sink;
        Pcg32Rng thinking(rng.next());
        for (unsigned step = 0; step < 600 && state.phase != Phase::finished; ++step) {
            if (state.phase == Phase::actions && current_player(state) == me) break;
            const Action action = opponents_.choose(board, state, thinking);
            if (apply(board, state, action, dice, sink) != ErrorCode::ok) break;
        }
        return advantage(evaluate(board, state, weights_), me, state.player_count);
    }

    static std::uint64_t hash_of(const State& state) {
        // `State` has no padding byte (static_assert in state.hpp): its bytes are enough
        return std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(&state), sizeof(State)));
    }
};

constexpr std::array<std::string_view, 4> kNames{"random", "heuristic", "beam", "look"};

}  // namespace

std::unique_ptr<Bot> make_heuristic_bot(const Weights& weights) { return std::make_unique<HeuristicBot>(weights); }

std::unique_ptr<Bot> make_beam_bot(unsigned width, unsigned depth, const Weights& weights, unsigned finalists) {
    return std::make_unique<BeamBot>(width, depth, finalists, weights);
}

/// `WIDTH:DEPTH` or `WIDTH:DEPTH:FINALISTS` (all three integers > 0; the last may be 0).
std::unique_ptr<Bot> parse_beam(std::string_view text, const Weights& weights) {
    std::array<unsigned, 3> numbers{0, 0, 0};
    std::size_t count = 0;
    while (true) {
        if (count == numbers.size()) return nullptr;
        const std::size_t colon = text.find(':');
        const std::string_view part = text.substr(0, colon);
        const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), numbers[count]);
        if (error != std::errc{} || end != part.data() + part.size()) return nullptr;
        ++count;
        if (colon == std::string_view::npos) break;
        text.remove_prefix(colon + 1);
    }
    if (count < 2 || numbers[0] == 0 || numbers[1] == 0) return nullptr;
    return make_beam_bot(numbers[0], numbers[1], weights, numbers[2]);
}

std::unique_ptr<Bot> make_bot(std::string_view full_name) {
    Weights weights;
    std::string_view name = full_name;
    if (const std::size_t at = full_name.find('@'); at != std::string_view::npos) {
        const auto loaded = load_weights(std::filesystem::path(std::string(full_name.substr(at + 1))));
        if (!loaded) return nullptr;
        weights = *loaded;
        name = full_name.substr(0, at);
    }
    if (name == "random") return std::make_unique<RandomBot>();
    if (name == "heuristic") return make_heuristic_bot(weights);
    if (name == "beam") return make_beam_bot(6, 6, weights, 0);
    if (name == "look") return make_beam_bot(6, 6, weights, 6);
    if (name.starts_with("beam:")) return parse_beam(name.substr(5), weights);
    return nullptr;
}

std::span<const std::string_view> bot_names() { return kNames; }

}  // namespace iraklia::bots
