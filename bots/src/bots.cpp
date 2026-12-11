#include "iraklia/bots/bot.hpp"

#include <array>
#include <limits>
#include <vector>

#include "iraklia/bots/evaluation.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

namespace {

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
class HeuristicBot final : public Bot {
public:
    Action choose(const Board& board, const State& state, Pcg32Rng& rng) override {
        legal_actions(board, state, *list_);
        if (list_->size() == 1) return (*list_)[0];
        const PlayerId me = current_player(state);
        if (state.phase == Phase::offerings) return choose_bid(state, me, rng);
        if (state.battle.kind != BattleKind::none) return choose_in_battle(board, state, me);
        return choose_move(board, state, me, rng);
    }
    std::string_view name() const noexcept override { return "heuristic"; }

private:
    std::unique_ptr<ActionList> list_ = std::make_unique<ActionList>();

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
        return legal ? advantage(evaluate(board, next), me, state.player_count) : 0.0;
    }

    Action choose_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        const std::uint64_t dice_seed = rng.next();
        const double now = advantage(evaluate(board, state), me, state.player_count);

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

constexpr std::array<std::string_view, 2> kNames{"random", "heuristic"};

}  // namespace

std::unique_ptr<Bot> make_bot(std::string_view name) {
    if (name == "random") return std::make_unique<RandomBot>();
    if (name == "heuristic") return std::make_unique<HeuristicBot>();
    return nullptr;
}

std::span<const std::string_view> bot_names() { return kNames; }

}  // namespace iraklia::bots
