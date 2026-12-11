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
#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

namespace {

#ifdef _MSC_VER
#pragma warning(disable : 4324)  // `State` est aligné : le remplissage de nos structures locales est voulu
#endif

/// Un coup légal au hasard, mais plutôt autre chose que finir son tour (sinon les parties ne vont
/// nulle part : on passerait presque toujours la main avant d'avoir joué).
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

/// Joue le coup qui améliore le plus l'évaluation de la position (un coup d'avance, dés tirés au
/// hasard). Termine son tour quand plus aucun coup n'améliore la position.
class HeuristicBot : public Bot {
public:
    explicit HeuristicBot(const Weights& weights) : weights_(weights) {}
    Action choose(const Board& board, const State& state, Pcg32Rng& rng) override {
        legal_actions(board, state, *list_);
        if (list_->size() == 1) return (*list_)[0];
        const PlayerId me = current_player(state);
        if (state.phase == Phase::offerings) return choose_bid(state, me, rng);
        if (state.battle.kind != BattleKind::none) return choose_in_battle(board, state, me);
        return choose_move(board, state, me, rng);
    }
    std::string_view name() const noexcept override { return "heuristic"; }

protected:
    Weights weights_;
    std::unique_ptr<ActionList> list_ = std::make_unique<ActionList>();

    /// Le coup à jouer hors offrandes et combats ; `list_` contient les coups légaux.
    virtual Action choose_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        return best_single_move(board, state, me, rng);
    }

    /// Ce qu'on attend de chaque dieu, à peu près : le plus cher est Athéna (Métropoles).
    static double god_value(const State& state, PlayerId me, God god) {
        switch (god) {
            case God::apollo: {
                unsigned islands = 0;
                for (const IslandId island : kIslands) islands += state.island_owner[island] == me ? 1U : 0U;
                return islands <= 1 ? 5.0 : 2.0;  // 4 PO au lieu de 1 pour qui n'a qu'une île
            }
            case God::poseidon: return 3.0;
            case God::ares: return 4.0;
            case God::zeus: return 3.0;
            case God::athena: return 5.0;
        }
        return 0.0;
    }
    static constexpr std::array<IslandId, 15> kIslands{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

    Action choose_bid(const State& state, PlayerId me, Pcg32Rng& rng) {
        double best = -std::numeric_limits<double>::infinity();
        std::vector<const Action*> ties;
        for (const Action& action : *list_) {
            const auto bid = action.get<PlaceBid>();
            const double value = god_value(state, me, bid.god) - 0.7 * bid.amount;
            if (value > best + 1e-9) {
                best = value;
                ties.clear();
            }
            if (value >= best - 1e-9) ties.push_back(&action);
        }
        return *ties[rng.below(static_cast<std::uint32_t>(ties.size()))];
    }

    /// Tient bon quand on est au moins aussi nombreux que l'adversaire ; sinon bat en retraite si possible.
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

        // Terminer son tour : on compare toutes les variantes à la plus simple, car la fin d'un
        // cycle change les PO de tout le monde et fausserait la comparaison avec `now`.
        const Action* plain_end = nullptr;
        for (const Action& action : *list_) {
            if (action.kind() == ActionKind::end_turn && action.get<EndTurn>().apollo_island == 0) plain_end = &action;
        }
        bool legal = false;
        const double end_base = plain_end ? value_after(board, state, me, *plain_end, dice_seed, legal) : 0.0;

        double best = 1e-9;  // un coup doit apporter quelque chose pour battre « finir son tour »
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

/// Recherche en faisceau sur le tour : explore des séquences d'actions du joueur (jusqu'à `depth`
/// actions, les `width` meilleures positions gardées à chaque étape), les juge par l'évaluation de la
/// position atteinte et joue la première action de la meilleure séquence. Les dés sont tirés avec la
/// même graine pour tous les coups comparés. La recherche est refaite à chaque action : après un
/// combat, la séquence prévue n'a plus de raison d'être valable.
class BeamBot final : public HeuristicBot {
public:
    BeamBot(unsigned width, unsigned depth, const Weights& weights)
        : HeuristicBot(weights), width_(width), depth_(depth) {}
    std::string_view name() const noexcept override { return "beam"; }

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

        // Terminer le tour tout de suite est toujours possible : c'est la référence à battre.
        double best_score = -std::numeric_limits<double>::infinity();
        Action best = (*list_)[0];
        std::vector<Candidate> candidates;
        std::vector<Node> next_beam;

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
                    candidates.push_back({index, action, score, hash_of(next), done, candidates.size()});
                    // un coup de plus qui ne rapporte rien ne vaut pas la peine : à score égal on garde le plus court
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
        return best;
    }

private:
    unsigned width_;
    unsigned depth_;
    ActionList scratch_;

    static std::uint64_t hash_of(const State& state) {
        // `State` n'a aucun octet de remplissage (static_assert dans state.hpp) : ses octets suffisent
        return std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(&state), sizeof(State)));
    }
};

constexpr std::array<std::string_view, 3> kNames{"random", "heuristic", "beam"};

}  // namespace

std::unique_ptr<Bot> make_heuristic_bot(const Weights& weights) { return std::make_unique<HeuristicBot>(weights); }

std::unique_ptr<Bot> make_beam_bot(unsigned width, unsigned depth, const Weights& weights) {
    return std::make_unique<BeamBot>(width, depth, weights);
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
    if (name == "beam") return make_beam_bot(6, 6, weights);
    if (name.starts_with("beam:")) {  // beam:LARGEUR:PROFONDEUR
        const std::string_view rest = name.substr(5);
        const std::size_t colon = rest.find(':');
        unsigned width = 0, depth = 0;
        if (colon != std::string_view::npos) {
            const char* end = rest.data() + rest.size();
            const auto [p1, e1] = std::from_chars(rest.data(), rest.data() + colon, width);
            const auto [p2, e2] = std::from_chars(rest.data() + colon + 1, end, depth);
            if (e1 == std::errc{} && e2 == std::errc{} && p1 == rest.data() + colon && p2 == end && width > 0 && depth > 0) {
                return make_beam_bot(width, depth, weights);
            }
        }
    }
    return nullptr;
}

std::span<const std::string_view> bot_names() { return kNames; }

}  // namespace iraklia::bots
