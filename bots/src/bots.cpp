#include "iraklia/bots/bot.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <limits>
#include <optional>
#include <vector>

#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/features.hpp"
#include "iraklia/bots/moves.hpp"
#include "iraklia/bots/offerings.hpp"
#include "iraklia/bots/value_net.hpp"
#include "iraklia/cycle.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

namespace {

bool g_auction_trace = false;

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

/// Début d'un tour simulé (veto, offrandes simulées) : comme le moteur au début du tour de `player`, ses
/// figurines d'île quittent le plateau, cartes défaussées. Sans cela, la liste (4 places) déborde à 4 ou 5
/// joueurs quand chacun a une figurine.
void release_own_figurines(State& state, PlayerId player) {
    decltype(state.figurines) kept;
    for (const Figurine& figurine : state.figurines) {
        if (figurine.player == player) {
            state.creature_discard.push_back(figurine.creature);
        } else {
            kept.push_back(figurine);
        }
    }
    state.figurines = kept;
}

/// Joue le coup qui améliore le plus l'évaluation de la position (un coup d'avance, dés tirés au
/// hasard). Termine son tour quand plus aucun coup n'améliore la position.
class HeuristicBot : public Bot {
public:
    explicit HeuristicBot(const Weights& weights, std::shared_ptr<const ValueNet> net = nullptr)
        : weights_(weights), net_(std::move(net)) {}
    Action choose(const Board& board, const State& real, Pcg32Rng& rng) override {
        bot_actions(board, real, *list_);
        if (list_->size() == 1) return (*list_)[0];
        const PlayerId me = current_player(real);
        aim_hostility(board, real, me);
        if (real.phase == Phase::offerings) return choose_bid(board, real, me, rng);
        if (real.battle.kind != BattleKind::none) return choose_in_battle(board, real, me);
        // Un joueur ne connaît pas l'ordre de la pioche des créatures ni celui des dieux cachés : le bot
        // non plus (dans l'arène, il voit l'état complet).
        State state = real;
        shuffle(rng, state.creature_draw.span());
        shuffle(rng, state.gods_hidden.span());
        drop_second_fleet_moves(real, me);
        const Action action = choose_move(board, state, me, rng);
        note_fleet_move(action);
        return action;
    }
    std::string_view name() const noexcept override { return "heuristic"; }

protected:
    Weights weights_;
    std::shared_ptr<const ValueNet> net_;  // s'il y en a un, il remplace l'évaluation écrite à la main

    /// Ce que vaut la position pour `me` : le réseau (part de victoire estimée), sinon l'avantage
    /// de l'évaluation écrite à la main. Partie finie : le résultat.
    double judge(const Board& board, const State& state, PlayerId me) const {
        double value = judge_position(board, state, me);
        if (state.phase == Phase::finished) return value;
        if (me == hostile_me_) value -= hostile_coef_ * win_share(board, state, hostile_target_);
        // Victoire en cours de cycle : si le cycle finissait maintenant, qui gagnerait (Métropoles, puis
        // or, comme le moteur) ? Une telle position vaut ±kWinScore / 2 : au-delà de toute position sans
        // vainqueur (le réseau ne dépasse pas ±net_scale × 14), en deçà d'une partie finie (un joueur qui
        // agit plus tard dans le cycle peut encore prendre une Métropole).
        const unsigned target = state.player_count == 2 ? 3U : 2U;
        std::uint8_t projected = 0;
        std::uint16_t richest = 0;
        for (PlayerId id = 1; id <= state.player_count; ++id) {
            if (metropolis_count(board, state, id) < target) continue;
            if (state.player(id).gold > richest) projected = 0;
            if (state.player(id).gold >= richest) {
                richest = state.player(id).gold;
                projected = static_cast<std::uint8_t>(projected | (1U << (id - 1U)));
            }
        }
        if (projected == 0) return value;
        const double scale = 0.1 * value;  // garde l'ordre entre deux positions du même côté
        if (((projected >> (me - 1U)) & 1U) != 0) return kWinScore / 2.0 / std::popcount(projected) + scale;
        return -kWinScore / 2.0 + scale;
    }

    /// Une flotte déjà déplacée dans le tour ne repart pas : chaque déplacement coûte 1 PO, et le chemin direct
    /// (jusqu'à 3 cases) atteint le même endroit pour 1 PO. Sans cela, la recherche, refaite à chaque action, pouvait
    /// déplacer une flotte puis la redéplacer depuis sa nouvelle case (partie test du 16/12). Les flottes qui
    /// étaient déjà sur la case peuvent partir.
    std::array<std::uint8_t, kMaxSea> arrived_{};
    std::tuple<std::uint16_t, PlayerId, std::uint8_t> arrived_turn_{};
    /// Seul le bot qui joue vraiment s'en souvient (les bots des simulations jouent des tours sans suite).
    virtual bool remembers_fleets() const { return false; }
    void drop_second_fleet_moves(const State& state, PlayerId me) {
        if (!remembers_fleets()) return;
        const auto turn = std::tuple{state.cycle, me, state.action_cursor};
        if (turn != arrived_turn_) {
            arrived_.fill(0);
            arrived_turn_ = turn;
            return;
        }
        thread_local const auto kept = std::make_unique<ActionList>();
        kept->clear();
        for (const Action& action : *list_) {
            if (moved_again(state, me, action)) continue;
            kept->push(action);
        }
        if (kept->size() == list_->size() || kept->size() == 0) return;
        list_->clear();
        for (const Action& action : *kept) list_->push(action);
    }
    /// `action` redéplacerait-elle une flotte arrivée plus tôt dans ce tour réel du bot ? Aussi consulté par la
    /// recherche du bot « plan » à sa racine, qui refait elle-même la liste des coups (sans cela, la garde ne
    /// protégeait que le bot heuristique : partie test 1.0.8 à 5 joueurs du 18/12). Les recherches faites pour
    /// un autre joueur, ou pour un autre tour, ne sont pas concernées.
    [[nodiscard]] bool moved_again(const State& state, PlayerId me, const Action& action) const {
        if (!remembers_fleets() || action.kind() != ActionKind::move_fleets) return false;
        if (std::tuple{state.cycle, me, state.action_cursor} != arrived_turn_) return false;
        const MoveFleets move = action.get<MoveFleets>();
        return arrived_[move.origin] > 0 && move.count + arrived_[move.origin] > state.fleets[move.origin].count();
    }
    void note_fleet_move(const Action& action) {
        if (!remembers_fleets() || action.kind() != ActionKind::move_fleets) return;
        const MoveFleets move = action.get<MoveFleets>();
        if (move.steps.empty()) return;
        arrived_[move.steps[move.steps.size() - 1].to] =
            static_cast<std::uint8_t>(arrived_[move.steps[move.steps.size() - 1].to] + move.count);
    }

    /// Part de victoire de `player` selon le réseau.
    double win_share(const Board& board, const State& state, PlayerId player) const {
        Features features;
        encode(board, state, player, features);
        return std::clamp(net_->predict(features), 1e-6, 1.0 - 1e-6);
    }

    /// Hostilité (`hostility`, idée d'un joueur humain : « me détester plus » quand il mène). Fixée au début de
    /// chaque décision : le joueur en tête aux yeux du réseau, s'il nous devance. Une baisse δ de sa part de
    /// victoire, répartie entre les autres, nous rapporte environ δ / ((n − 1) p (1 − p)) en logit ; le jugement
    /// la compte `hostility` fois en plus. Les jugements du point de vue d'un autre joueur n'en tiennent pas compte.
    PlayerId hostile_me_ = 0;
    PlayerId hostile_target_ = 0;
    double hostile_coef_ = 0.0;
    void aim_hostility(const Board& board, const State& state, PlayerId me) {
        hostile_me_ = 0;
        hostile_target_ = 0;
        hostile_coef_ = 0.0;
        if (!net_ || weights_.hostility <= 0.0 || state.player_count < 3 || state.phase == Phase::finished) return;
        double best = 0.0;
        for (PlayerId id = 1; id <= state.player_count; ++id) {
            if (id == me) continue;
            const double share = win_share(board, state, id);
            if (share > best) {
                best = share;
                hostile_target_ = id;
            }
        }
        const double mine = win_share(board, state, me);
        if (best <= mine) {
            hostile_target_ = 0;
            return;
        }
        hostile_me_ = me;
        hostile_coef_ = weights_.hostility * weights_.net_scale /
                        (static_cast<double>(state.player_count - 1U) * std::max(0.1, mine * (1.0 - mine)));
    }

    double judge_position(const Board& board, const State& state, PlayerId me) const {
        if (!net_) return advantage(evaluate(board, state, weights_), me, state.player_count);
        if (state.phase == Phase::finished) {
            const auto winners = static_cast<unsigned>(std::popcount(state.winners));
            return ((state.winners >> (me - 1U)) & 1U) != 0 ? kWinScore / winners : -kWinScore;
        }
        Features features;
        encode(board, state, me, features);
        const double p = std::clamp(net_->predict(features), 1e-6, 1.0 - 1e-6);
        double value = weights_.net_scale * std::log(p / (1.0 - p));
        if (weights_.hand_mix != 0.0) value += weights_.hand_mix * advantage(evaluate(board, state, weights_), me, state.player_count);
        return value;
    }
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

    virtual Action choose_bid(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        if (weights_.win_watch > 0.5) {
            if (const auto bid = win_block_bid(board, state, me, rng)) return Action::make(*bid);
        }
        if (weights_.veto > 0.5) {
            if (const auto bid = veto_bid(board, state, me, rng)) return Action::make(*bid);
        }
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

    /// Victoire en un tour (`win_watch`, remarque d'un joueur humain qui gagnait ainsi : deux Métropoles en un tour,
    /// une volée et une bâtie, ou Sphinx puis Pégase). Pour chaque adversaire et chaque dieu qu'il peut encore obtenir,
    /// on cherche s'il gagne avec : si oui, on mise sur ce dieu assez haut pour qu'il ne puisse plus surenchérir (la
    /// moins chère de ces mises). Si aucune mise ne le bloque, rien de spécial (une surenchère qu'il peut couvrir ne
    /// sert qu'à nous ruiner).
    std::optional<PlaceBid> win_block_bid(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        if (state.player_count < 3) return std::nullopt;
        const std::uint64_t seed = rng.next();
        std::array<bool, 8> threatened{};
        std::array<std::uint16_t, 8> their_gold{};  // l'or du plus riche des adversaires qui gagnent avec ce dieu
        bool any = false;
        for (PlayerId who = 1; who <= state.player_count; ++who) {
            if (who == me) continue;
            if (std::ranges::find(state.apollo_order, who) != state.apollo_order.end()) continue;
            std::optional<God> held;
            for (std::size_t g = 0; g < state.bids.size(); ++g)
                if (state.bids[g].player == who) held = static_cast<God>(g);
            for (const God god : state.gods_visible) {
                if (god == God::apollo || (held && *held != god)) continue;
                const Bid& bid = state.bids[static_cast<std::size_t>(god)];
                const auto amount = static_cast<std::uint8_t>(bid.player == who ? bid.amount : bid.player == 0 ? 1U : bid.amount + 1U);
                if (offering_cost(state.player(who), amount) > state.player(who).gold) continue;
                if (!wins_this_turn(board, state, who, god, amount, seed)) continue;
                const auto g = static_cast<std::size_t>(god);
                threatened[g] = true;
                their_gold[g] = std::max(their_gold[g], state.player(who).gold);
                any = true;
            }
        }
        if (!any) return std::nullopt;
        std::optional<PlaceBid> best;
        for (const Action& action : *list_) {
            const PlaceBid bid = action.get<PlaceBid>();
            const auto g = static_cast<std::size_t>(bid.god);
            if (bid.god == God::apollo || !threatened[g]) continue;
            // Il ne peut plus surenchérir : la mise suivante lui coûterait plus que son or (Prêtres comptés au plus
            // large : on suppose qu'il en a assez pour la réduire de son maximum).
            bool blocks = true;
            for (PlayerId who = 1; who <= state.player_count; ++who) {
                if (who == me) continue;
                if (offering_cost(state.player(who), static_cast<std::uint16_t>(bid.amount + 1U)) <= their_gold[g] &&
                    state.player(who).gold == their_gold[g]) {
                    blocks = false;
                }
            }
            if (blocks && (!best || bid.amount < best->amount)) best = bid;
        }
        return best;
    }

    /// `who` gagne-t-il dans son tour avec `god` (payé `amount`) ? Recherche en faisceau tournée vers la victoire
    /// (Métropoles, puis Philosophes, types de bâtiments, évaluation à la main), sans les coups de flottes (ils ne
    /// prennent pas d'île) ; dés différents d'une branche à l'autre, les branches heureuses restent dans le faisceau.
    bool wins_this_turn(const Board& board, const State& state, PlayerId who, God god, std::uint8_t amount,
                        std::uint64_t seed) const {
        const unsigned target = 2U;
        State base = state;
        base.phase = Phase::actions;
        base.action_order.clear();
        base.action_order.push_back({who, god});
        base.action_cursor = 0;
        base.turn = {};
        base.displaced = {};
        PlayerState& them = base.player(who);
        them.gold = static_cast<std::uint16_t>(them.gold - std::min<unsigned>(them.gold, offering_cost(them, amount)));
        release_own_figurines(base, who);
        return wins_from(board, base, who, target, seed);
    }

    /// `who`, à qui c'est le tour dans `base` (phase d'actions), atteint-il `target` Métropoles dans ce tour ?
    bool wins_from(const Board& board, const State& base, PlayerId who, unsigned target, std::uint64_t seed) const {
        if (metropolis_count(board, base, who) >= target) return true;
        const auto progress = [&](const State& s) {
            return 1000.0 * metropolis_count(board, s, who) + 60.0 * s.player(who).philosophers +
                   evaluate(board, s, weights_).score[who - 1U];
        };
        struct Node {
            State state;
            double score;
        };
        std::vector<Node> beam{{base, progress(base)}};
        std::vector<Node> next;
        std::vector<std::uint64_t> seen;
        ActionList actions;
        NullSink sink;
        std::uint64_t branch = 0;
        constexpr std::size_t kWidth = 24;
        for (unsigned depth = 0; depth < 12 && !beam.empty(); ++depth) {
            next.clear();
            for (const Node& node : beam) {
                bot_actions(board, node.state, actions);
                for (const Action& action : actions) {
                    const ActionKind kind = action.kind();
                    if (kind == ActionKind::end_turn || kind == ActionKind::move_fleets || kind == ActionKind::recruit_fleets) continue;
                    State child = node.state;
                    Pcg32Rng dice(seed ^ (0x9E3779B97F4A7C15ULL * ++branch));
                    if (apply(board, child, action, dice, sink) != ErrorCode::ok) continue;
                    // Les décisions des autres pendant son tour (combat : tenir) se prennent sans chercher.
                    for (unsigned guard = 0; guard < 20 && child.phase == Phase::actions && current_player(child) != who; ++guard) {
                        ActionList replies;
                        legal_actions(board, child, replies);
                        if (replies.size() == 0) break;
                        Action reply = replies[0];
                        for (const Action& r : replies)
                            if (r.kind() == ActionKind::stand) reply = r;
                        if (apply(board, child, reply, dice, sink) != ErrorCode::ok) break;
                    }
                    if (metropolis_count(board, child, who) >= target) return true;
                    if (child.phase != Phase::actions || current_player(child) != who) continue;
                    next.push_back({std::move(child), 0.0});
                    next.back().score = progress(next.back().state);
                }
            }
            std::ranges::sort(next, [](const Node& a, const Node& b) { return a.score > b.score; });
            beam.clear();
            seen.clear();
            for (Node& node : next) {
                if (beam.size() == kWidth) break;
                // Deux positions de même score sont presque toujours la même, atteinte dans un autre ordre.
                const auto hash = std::bit_cast<std::uint64_t>(node.score);
                if (std::ranges::find(seen, hash) != seen.end()) continue;
                seen.push_back(hash);
                beam.push_back(std::move(node));
            }
        }
        return false;
    }

    /// Veto (`veto`) : un adversaire tient un dieu. Si son tour avec ce dieu nous laisse dans une position
    /// pire que si nous perdions toutes nos PO pour l'en empêcher, on surenchérit au minimum. Le critère
    /// suppose le pire pour nous (toutes nos réserves perdues) : pas de bluff, un blocage seulement quand
    /// le laisser faire coûte plus cher que tout ce qu'on a. Parmi plusieurs dieux, le plus grand écart.
    std::optional<PlaceBid> veto_bid(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        // On ne bloque que le joueur en tête (le meilleur aux yeux du réseau, chacun vu par lui-même), ou
        // n'importe qui dont le tour le ferait gagner : sinon les bloqueurs se ruinent entre eux.
        PlayerId leader = 0;
        double leader_value = -std::numeric_limits<double>::infinity();
        for (PlayerId id = 1; id <= state.player_count; ++id) {
            const double value = judge_position(board, state, id);
            if (value > leader_value) {
                leader_value = value;
                leader = id;
            }
        }
        double best_gap = 0.0;
        std::optional<PlaceBid> best;
        for (const Action& action : *list_) {
            const PlaceBid bid = action.get<PlaceBid>();
            if (bid.god == God::apollo) continue;
            const Bid& holder = state.bids[static_cast<std::size_t>(bid.god)];
            if (holder.player == 0 || holder.player == me || bid.amount != holder.amount + 1U) continue;
            // Hors leader, seul un joueur à une Métropole de la victoire peut gagner avec son tour.
            const unsigned target = state.player_count == 2 ? 3U : 2U;
            if (holder.player != leader && metropolis_count(board, state, holder.player) + 1U < target) continue;
            double let_value = 0.0;
            const double gap = veto_gap(board, state, me, holder.player, bid.god, holder.amount, rng, let_value);
            if (holder.player != leader && let_value > -kWinScore / 4.0) continue;
            if (gap > best_gap) {
                best_gap = gap;
                best = bid;
            }
        }
        return best;
    }

    /// Ce que nous coûte de laisser `holder` jouer `god` (payé `amount`), comparé à perdre toutes nos PO :
    /// > 0 quand le laisser faire est pire. Son tour est joué par l'heuristique, sans réseau (vitesse).
    double veto_gap(const Board& board, const State& state, PlayerId me, PlayerId holder, God god, std::uint8_t amount,
                    Pcg32Rng& rng, double& let_value) {
        State base = state;
        base.phase = Phase::actions;
        base.action_order.clear();
        base.action_order.push_back({holder, god});
        base.action_cursor = 0;
        base.turn = {};
        base.displaced = {};
        PlayerState& them = base.player(holder);
        them.gold = static_cast<std::uint16_t>(them.gold - std::min<unsigned>(them.gold, offering_cost(them, amount)));
        release_own_figurines(base, holder);

        // Bloqué : nous avons tout dépensé, et il joue le dieu qui nous fait le plus mal parmi les autres
        // (sans payer : on le suppose au mieux pour lui), ou Apollon (pas d'action).
        // Le tour avec ce dieu d'abord : si même « bloqué sans qu'il joue » ne vaut pas mieux, inutile de
        // simuler ses autres dieux (le cas bloqué ne peut que baisser).
        const std::uint64_t seed = rng.next();
        State let = base;  // il joue son tour avec ce dieu
        play_turn(board, let, holder, seed);
        let_value = judge(board, let, me);

        State idle = base;
        idle.player(me).gold = 0;
        double block_value = judge(board, idle, me);
        for (const God other : state.gods_visible) {
            if (block_value <= let_value) break;
            if (other == god || other == God::apollo) continue;
            State blocked = idle;
            blocked.player(holder).gold = state.player(holder).gold;
            blocked.action_order[0].god = other;
            play_turn(board, blocked, holder, seed);
            block_value = std::min(block_value, judge(board, blocked, me));
        }
        return block_value - let_value;
    }
    /// Joue le tour de `who` dans `state` (sans le terminer) : ici l'heuristique à un coup, dés fixés par
    /// `seed` ; la recherche en faisceau le remplace par la sienne.
    virtual void play_turn(const Board& board, State& state, PlayerId who, std::uint64_t seed) {
        if (!sim_) sim_ = std::make_unique<HeuristicBot>(weights_);
        Pcg32Rng rng(seed);
        for (unsigned step = 0; step < 60 && state.phase == Phase::actions; ++step) {
            const PlayerId current = current_player(state);
            if (current != who && state.battle.kind == BattleKind::none && state.pending_metropolis == 0) break;
            const Action move = sim_->choose(board, state, rng);
            if (move.kind() == ActionKind::end_turn && current == who) break;
            NullSink sink;
            if (apply(board, state, move, rng, sink) != ErrorCode::ok) break;
        }
    }
    std::unique_ptr<HeuristicBot> sim_;  // joue le tour adverse dans `play_turn`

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
        if (legal && action.kind() == ActionKind::replace_creature) return judge_replace(board, state, action, me, dice_seed);
        return legal ? judge(board, next, me) : 0.0;
    }

    /// Remplacer une créature (Zeus) tire la première carte de la pioche, dont on ne connaît pas l'ordre :
    /// on juge la moyenne sur plusieurs ordres, au lieu de croire à celui qu'on a tiré.
    static constexpr unsigned kDrawSamples = 8;
    double judge_replace(const Board& board, const State& from, const Action& action, PlayerId me,
                         std::uint64_t seed) const {
        double total = 0.0;
        unsigned count = 0;
        for (unsigned k = 0; k < kDrawSamples; ++k) {
            State next = from;
            Pcg32Rng order(seed + 0x9E3779B97F4A7C15ULL * (k + 1U));
            shuffle(order, next.creature_draw.span());
            Pcg32Rng dice(seed);
            NullSink sink;
            if (apply(board, next, action, dice, sink) != ErrorCode::ok) continue;
            total += judge(board, next, me);
            ++count;
        }
        return count > 0 ? total / count : 0.0;
    }

    Action best_single_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) {
        const std::uint64_t dice_seed = rng.next();
        const double now = judge(board, state, me);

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
    BeamBot(unsigned width, unsigned depth, unsigned finalists, const Weights& weights,
            std::shared_ptr<const ValueNet> net, unsigned reply_width = 0, unsigned reply_depth = 0, unsigned samples = 1)
        : HeuristicBot(weights, net), width_(width), depth_(depth), finalists_(finalists), reply_width_(reply_width),
          reply_depth_(reply_depth), samples_(samples), opponents_(weights) {}
    std::string_view name() const noexcept override { return plan_ != 0 ? "plan" : finalists_ > 0 ? "look" : "beam"; }
    bool remembers_fleets() const override { return true; }

protected:
    Action choose_move(const Board& board, const State& state, PlayerId me, Pcg32Rng& rng) override {
        const std::uint64_t seed = rng.next();
        if ((plan_ & kPlanAuction) != 0 && net_) {
            if (const auto deny = deny_win(board, state, me, seed)) return *deny;
        }
        // Avec `rotation`, faire tourner la piste (Zeus) se décide à part, en regardant ce que chaque carte
        // de la pioche permettrait ; la recherche ne compare alors que des tours sans rotation.
        const bool rotation = weights_.rotation > 0.5 &&
                              std::ranges::any_of(*list_, [](const Action& a) { return a.kind() == ActionKind::replace_creature; });
        std::vector<Finalist> finals;  // les fins de séquence, pour la simulation des tours adverses
        ops_ = 0;
        Plan plan = search(board, state, me, seed, width_, depth_, !rotation, finalists_ > 0 ? &finals : nullptr);
        if ((plan_ & kPlanDeepen) != 0 && budget_ > 0) plan = deepen(board, state, me, seed, !rotation, finals, plan);
        // On ne se demande s'il faut tourner qu'au moment d'acheter une créature ou de finir le tour ; avant,
        // les autres coups (recruter, bâtir) se jouent sans engager la piste (deux fois plus rapide).
        const bool decide = plan.first.kind() == ActionKind::buy_creature || plan.first.kind() == ActionKind::end_turn;
        if (rotation && decide) {
            if (const auto slot = rotation_slot(board, state, me, seed, plan.score)) {
                return Action::make(ReplaceCreature{me, *slot});
            }
        }
        if (finalists_ == 0 || finals.empty()) return plan.first;
        return best_after_replies(board, me, seed, finals, rng);
    }

    /// Offrandes du bot « plan » : chaque dieu vaut la position après le tour qu'on jouerait avec lui (même
    /// recherche, jugée par le réseau), mise payée. Le tour est simulé une fois par dieu, à la plus petite mise
    /// possible ; une mise plus forte retire l'or en plus avant de juger. Une mise non-Apollon peut être
    /// délogée : probabilité de la garder `hold` (poids), sinon on se rabat sur Apollon.
    Action choose_bid(const Board& board, const State& real, PlayerId me, Pcg32Rng& rng) override {
        if ((plan_ & kPlanAuction) != 0 && net_) return auction_bid(board, real, me, rng);
        if ((plan_ & kPlanBids) == 0) return HeuristicBot::choose_bid(board, real, me, rng);
        if (weights_.win_watch > 0.5) {
            if (const auto bid = win_block_bid(board, real, me, rng)) return Action::make(*bid);
        }
        if (weights_.veto > 0.5) {
            if (const auto bid = veto_bid(board, real, me, rng)) return Action::make(*bid);
        }
        State state = real;  // l'ordre de la pioche et des dieux cachés est inconnu
        shuffle(rng, state.creature_draw.span());
        shuffle(rng, state.gods_hidden.span());
        const std::uint64_t seed = rng.next();
        // Ce que vaut 1 PO pour le jugement : le gain d'un tour s'exprime en PO, unité de `bid_score`.
        State poorer = state;
        poorer.player(me).gold = static_cast<std::uint16_t>(poorer.player(me).gold > 0 ? poorer.player(me).gold - 1U : 0U);
        const double gold_worth = std::max(0.05, judge(board, state, me) - judge(board, poorer, me));
        // Un tour simulé par (dieu, prix payé) : le tour dépense l'or qui reste, une mise plus forte change le tour.
        std::vector<std::tuple<God, std::uint16_t, double>> played;
        const auto value_of = [&](God god, std::uint16_t paid) {
            for (const auto& [g, p, v] : played)
                if (g == god && p == paid) return v;
            State after = state;
            after.phase = Phase::actions;
            after.action_order.clear();
            after.action_order.push_back({me, god});
            after.action_cursor = 0;
            after.turn = {};
            after.displaced = {};
            release_own_figurines(after, me);
            PlayerState& self = after.player(me);
            self.gold = static_cast<std::uint16_t>(self.gold - std::min<unsigned>(self.gold, paid));
            // même position, aucun coup joué ; avec kPlanBidRisk, le risque de chaque position est retranché
            // (un dieu qui met une garnison ou coupe un pont de flottes vaut le risque qu'il évite)
            const bool risky = (plan_ & kPlanBidRisk) != 0;
            const double idle = judge(board, after, me) - (risky ? risk(board, after, me, seed) : 0.0);
            play_turn(board, after, me, seed);
            const double end = judge(board, after, me) - (risky ? risk(board, after, me, seed) : 0.0);
            const double v = (end - idle) / gold_worth;  // gain du tour, en PO
            played.emplace_back(god, paid, v);
            return v;
        };
        // Ce que perd le joueur en tête (hostilité) si on le déloge de `god` : son tour avec ce dieu, joué par la
        // même recherche de son point de vue, compté comme la baisse de sa part de victoire dans notre jugement.
        std::array<double, 8> lost;
        lost.fill(-1.0);
        const auto leader_loss = [&](God god) {
            double& cached = lost[static_cast<std::size_t>(god)];
            if (cached >= 0.0) return cached;
            const PlayerId leader = hostile_target_;
            const Bid& held = state.bids[static_cast<std::size_t>(god)];
            State turn = state;
            turn.phase = Phase::actions;
            turn.action_order.clear();
            turn.action_order.push_back({leader, god});
            turn.action_cursor = 0;
            turn.turn = {};
            turn.displaced = {};
            release_own_figurines(turn, leader);
            PlayerState& them = turn.player(leader);
            them.gold = static_cast<std::uint16_t>(them.gold - std::min<unsigned>(them.gold, offering_cost(them, held.amount)));
            const double idle = win_share(board, turn, leader);
            play_turn(board, turn, leader, seed);
            cached = std::max(0.0, hostile_coef_ * (win_share(board, turn, leader) - idle));
            return cached;
        };
        // Seules la plus petite mise de chaque dieu et les deux suivantes sont jugées (le blocage cher est
        // l'affaire du veto).
        std::array<unsigned, 8> lowest;
        lowest.fill(std::numeric_limits<unsigned>::max());
        for (const Action& action : *list_) {
            const PlaceBid bid = action.get<PlaceBid>();
            lowest[static_cast<std::size_t>(bid.god)] = std::min<unsigned>(lowest[static_cast<std::size_t>(bid.god)], bid.amount);
        }
        // Les mises du plus petit montant d'abord : la première simulation d'un dieu se fait au moins cher.
        std::vector<const Action*> order;
        for (const Action& action : *list_) order.push_back(&action);
        std::stable_sort(order.begin(), order.end(), [](const Action* a, const Action* b) {
            return a->get<PlaceBid>().amount < b->get<PlaceBid>().amount;
        });
        // Apollon n'a pas d'action à simuler : sa valeur est celle de `bid_score` (revenu, pénalité de tempo).
        double fallback = -std::numeric_limits<double>::infinity();
        for (const Action* action : order) {
            const PlaceBid bid = action->get<PlaceBid>();
            if (bid.god == God::apollo) fallback = std::max(fallback, bid_score(board, state, bid, weights_));
        }
        // Apollon tôt, quand un dieu est encore libre, laisse les dieux pas chers aux autres (remarque d'un joueur
        // humain : en milieu de partie, prendre un dieu pas cher fait avancer vers la victoire). Apollon reste
        // possible avec une seule île (4 PO), ou si aucun dieu libre n'apporte rien à notre tour.
        unsigned islands = 0;
        for (const IslandId island : board.island_ids) islands += state.island_owner[island] == me ? 1U : 0U;
        // À 2 et 3 joueurs, Apollon reste bon (à 2, chaque pion Apollon rapporte : 42 % au lieu de 65,5 % contre
        // `look` avec cette règle).
        bool open_god = false;
        if (islands > 1 && state.player_count >= apollo_players()) {
            for (const God god : state.gods_visible) {
                if (god == God::apollo || state.bids[static_cast<std::size_t>(god)].player != 0) continue;
                if (state.player(me).gold < offering_cost(state.player(me), 1)) continue;
                if (value_of(god, static_cast<std::uint16_t>(offering_cost(state.player(me), 1))) > 0.0) open_god = true;
            }
        }
        double best = -std::numeric_limits<double>::infinity();
        std::vector<const Action*> ties;
        for (const Action* action : order) {
            const PlaceBid bid = action->get<PlaceBid>();
            if (bid.god == God::apollo && open_god) continue;
            if (bid.amount > lowest[static_cast<std::size_t>(bid.god)] + 2U) continue;
            // Se surenchérir avec un pion libre ne sert à rien (voir bid_score).
            if (bid.god != God::apollo && state.bids[static_cast<std::size_t>(bid.god)].player == me &&
                state.displaced.player != me) {
                continue;
            }
            double value = 0.0;
            if (bid.god == God::apollo) {
                value = bid_score(board, state, bid, weights_) - apollo_gift(state, me);
            } else {
                // Comme `bid_score`, la valeur propre du dieu remplacée par le gain du tour simulé (en PO).
                const auto paid = static_cast<std::uint16_t>(offering_cost(state.player(me), bid.amount));
                const double hold = hold_chance(board, state, me, bid);
                // Priver les adversaires (part `denial` de `god_value`) : la simulation ne voit que notre tour.
                Weights no_denial = weights_;
                no_denial.denial = 0.0;
                const double denial = iraklia::bots::god_value(board, state, me, bid.god, weights_) -
                                      iraklia::bots::god_value(board, state, me, bid.god, no_denial);
                double kept = weights_.gold * value_of(bid.god, paid) + denial;
                // Hostilité : déloger le joueur en tête lui retire le tour qu'il jouerait avec ce dieu.
                if (hostile_me_ == me && state.bids[static_cast<std::size_t>(bid.god)].player == hostile_target_) {
                    kept += weights_.gold * leader_loss(bid.god) / gold_worth;
                }
                value = hold * kept + (1.0 - hold) * (std::isfinite(fallback) ? fallback : 0.0) -
                        weights_.bid_cost * weights_.gold * paid;
            }
            if (value > best + 1e-9) {
                best = value;
                ties.clear();
            }
            if (value >= best - 1e-9) ties.push_back(action);
        }
        if (ties.empty()) return HeuristicBot::choose_bid(board, real, me, rng);
        return *ties[rng.below(static_cast<std::uint32_t>(ties.size()))];
    }

    // --- Recherche dans l'enchère (kPlanAuction) -----------------------------------------------------------------
    // L'enchère est un petit jeu : on l'explore jusqu'au début des actions, chaque joueur choisissant la mise qui
    // maximise sa propre part de victoire (max-n), jugée par le réseau à la feuille. Aucune formule de mise :
    // garder ou perdre son dieu, laisser un dieu pas cher, bloquer, tout vient de l'arbre. Là où le réseau est
    // aveugle (une victoire dans le cycle), la feuille est prolongée par une recherche du tour du joueur qui
    // menace, dans l'ordre réel de la file (`auction_leaf`).

    using Shares = std::array<double, kMaxPlayers>;
    static constexpr unsigned kAuctionKeep = 3;   // mises gardées par nœud sous la racine (les meilleures à un coup)
    static constexpr unsigned kAuctionPlies = 10; // au-delà, une seule mise par nœud (la meilleure à un coup)
    static constexpr unsigned kAuctionEnd = 30;   // au-delà, chacun se replie sur Apollon : l'enchère se termine

    /// La plus forte mise que `who` peut payer (Prêtres comptés).
    static unsigned max_bid(const State& state, PlayerId who) {
        unsigned amount = 0;
        while (amount < 60 && offering_cost(state.player(who), static_cast<std::uint16_t>(amount + 1U)) <= state.player(who).gold) ++amount;
        return amount;
    }

    /// Les mises à explorer pour le joueur qui doit miser : par dieu, la moins chère, la mise « imprenable » (la
    /// plus petite qu'aucun adversaire ne peut couvrir), et à la racine les deux suivantes ; plus Apollon.
    void auction_candidates(const Board& board, const State& state, bool root, ActionList& legal, std::vector<Action>& out) const {
        out.clear();
        legal_actions(board, state, legal);
        const PlayerId mover = current_player(state);
        unsigned richest = 0;
        for (PlayerId other = 1; other <= state.player_count; ++other)
            if (other != mover) richest = std::max(richest, max_bid(state, other));
        std::array<unsigned, 8> lowest;
        lowest.fill(std::numeric_limits<unsigned>::max());
        for (const Action& action : legal) {
            const PlaceBid bid = action.get<PlaceBid>();
            lowest[static_cast<std::size_t>(bid.god)] = std::min<unsigned>(lowest[static_cast<std::size_t>(bid.god)], bid.amount);
        }
        for (const Action& action : legal) {
            const PlaceBid bid = action.get<PlaceBid>();
            if (bid.god == God::apollo) {
                out.push_back(action);
                continue;
            }
            // Se surenchérir avec un pion libre ne sert à rien.
            if (state.bids[static_cast<std::size_t>(bid.god)].player == mover && state.displaced.player != mover) continue;
            const unsigned low = lowest[static_cast<std::size_t>(bid.god)];
            const bool cheap = bid.amount == low || (root && bid.amount <= low + 2U);
            const bool safe = bid.amount == std::max(low, richest);
            if (cheap || safe) out.push_back(action);
        }
    }

    /// Parts de victoire de chacun selon le réseau.
    Shares shares_of(const Board& board, const State& state) const {
        Shares shares{};
        if (state.phase == Phase::finished) {
            const auto winners = static_cast<double>(std::popcount(static_cast<unsigned>(state.winners)));
            for (PlayerId id = 1; id <= state.player_count; ++id)
                shares[id - 1U] = ((state.winners >> (id - 1U)) & 1U) != 0 && winners > 0 ? 1.0 / winners : 0.0;
            return shares;
        }
        for (PlayerId id = 1; id <= state.player_count; ++id) shares[id - 1U] = win_share(board, state, id);
        return shares;
    }

    /// `who` gagne-t-il à son tour (case `slot` de la file), les joueurs d'avant n'ayant rien fait ? Mémorisé par
    /// (joueur, dieu, or, créature retirée de la piste) : le reste de la position ne change pas dans l'enchère.
    bool auction_wins(const Board& board, const State& leaf, std::size_t slot, Creature removed) {
        const PlayerId who = leaf.action_order[slot].player;
        const God god = leaf.action_order[slot].god;
        const std::uint16_t gold = leaf.player(who).gold;
        for (const auto& [w, g, o, c, result] : auction_wins_)
            if (w == who && g == god && o == gold && c == removed) return result;
        State base = leaf;
        base.action_cursor = static_cast<std::uint8_t>(slot);
        base.turn = {};
        release_own_figurines(base, who);
        if (removed != Creature::none)
            for (Creature& creature : base.creature_track)
                if (creature == removed) creature = Creature::none;
        const unsigned target = leaf.player_count == 2 ? 3U : 2U;
        const bool result = wins_from(board, base, who, target, auction_seed_);
        auction_wins_.emplace_back(who, god, gold, removed, result);
        return result;
    }

    /// Feuille de l'enchère : le début des actions. Le réseau juge ; mais si un joueur gagne à son tour (recherche
    /// de son tour, dans l'ordre de la file), il prend tout, sauf si un joueur qui passe avant lui peut l'en
    /// empêcher en achetant une créature de la piste (c'est ce que fait un joueur qui tient le premier dieu).
    Shares auction_leaf(const Board& board, const State& leaf) {
        Shares shares = shares_of(board, leaf);
        if (leaf.phase != Phase::actions) return shares;
        for (std::size_t slot = leaf.action_cursor; slot < leaf.action_order.size(); ++slot) {
            const PlayerId who = leaf.action_order[slot].player;
            if (leaf.action_order[slot].god == God::apollo) continue;
            if (!auction_wins(board, leaf, slot, Creature::none)) continue;
            bool denied = false;
            for (std::size_t before = leaf.action_cursor; before < slot && !denied; ++before) {
                const PlayerId blocker = leaf.action_order[before].player;
                if (blocker == who) continue;
                for (std::size_t place = 0; place < leaf.creature_track.size() && !denied; ++place) {
                    const Creature creature = leaf.creature_track[place];
                    if (creature == Creature::none) continue;
                    // peut-il la payer ? (prix de la place, Temples comptés par le moteur)
                    State turn = leaf;
                    turn.action_cursor = static_cast<std::uint8_t>(before);
                    turn.turn = {};
                    bot_actions(board, turn, scratch_);
                    bool buyable = false;
                    for (const Action& action : scratch_)
                        buyable = buyable || (action.kind() == ActionKind::buy_creature && action.get<BuyCreature>().slot == place);
                    if (buyable && !auction_wins(board, leaf, slot, creature)) denied = true;
                }
            }
            if (denied) continue;
            shares.fill(0.0);
            shares[who - 1U] = 1.0;
            return shares;
        }
        return shares;
    }

    Shares auction_node(const Board& board, const State& state, unsigned ply, Pcg32Rng& dice) {
        if (state.phase != Phase::offerings) return auction_leaf(board, state);
        if (auction_lists_.size() <= ply) auction_lists_.push_back(std::make_unique<ActionList>());
        std::vector<Action> candidates;
        auction_candidates(board, state, false, *auction_lists_[ply], candidates);
        // Trop profond : on ne juge pas une enchère inachevée (une surenchère sans fin entre adversaires y cacherait
        // une victoire dans le cycle), on la termine : d'abord sans brancher, puis chaque joueur délogé sur Apollon.
        if (ply >= kAuctionEnd)
            std::erase_if(candidates, [](const Action& action) { return action.get<PlaceBid>().god != God::apollo; });
        const PlayerId mover = current_player(state);
        NullSink sink;
        // Les meilleures mises à un coup, du point de vue de celui qui mise.
        std::vector<std::pair<double, State>> children;
        for (const Action& action : candidates) {
            State child = state;
            if (apply(board, child, action, dice, sink) != ErrorCode::ok) continue;
            ++ops_;
            const double quick = child.phase == Phase::finished ? shares_of(board, child)[mover - 1U] : win_share(board, child, mover);
            children.emplace_back(quick, child);
        }
        if (children.empty()) return shares_of(board, state);
        std::ranges::sort(children, [](const auto& a, const auto& b) { return a.first > b.first; });
        const std::size_t keep = ply >= kAuctionPlies ? 1U : kAuctionKeep;
        if (children.size() > keep) children.resize(keep);
        Shares best{};
        bool first = true;
        for (const auto& [quick, child] : children) {
            const Shares shares = auction_node(board, child, ply + 1U, dice);
            if (first || shares[mover - 1U] > best[mover - 1U]) best = shares;
            first = false;
        }
        return best;
    }

    Action auction_bid(const Board& board, const State& real, PlayerId me, Pcg32Rng& rng) {
        State state = real;  // l'ordre de la pioche et des dieux cachés est inconnu
        shuffle(rng, state.creature_draw.span());
        shuffle(rng, state.gods_hidden.span());
        auction_seed_ = rng.next();
        auction_wins_.clear();
        Pcg32Rng dice(auction_seed_);
        NullSink sink;
        std::vector<Action> candidates;
        if (auction_lists_.empty()) auction_lists_.push_back(std::make_unique<ActionList>());
        auction_candidates(board, state, true, *auction_lists_[0], candidates);
        double best = -1.0;
        std::vector<Action> ties;
        for (const Action& action : candidates) {
            State child = state;
            if (apply(board, child, action, dice, sink) != ErrorCode::ok) continue;
            // Une mise plus chère pour le même résultat ne vaut jamais mieux : l'or payé départage.
            const double value = auction_node(board, child, 1, dice)[me - 1U] - 1e-4 * action.get<PlaceBid>().amount;
            if (g_auction_trace)
                std::fprintf(stderr, "  enchère : dieu %u à %u -> %.3f\n", static_cast<unsigned>(action.get<PlaceBid>().god),
                             static_cast<unsigned>(action.get<PlaceBid>().amount), value);
            if (value > best + 1e-9) {
                best = value;
                ties.clear();
            }
            if (value >= best - 1e-9) ties.push_back(action);
        }
        if (g_auction_trace)
            for (const auto& [w, g, o, c, result] : auction_wins_)
                std::fprintf(stderr, "  victoire dans le cycle ? J%u dieu %u or %u sans créature %u : %s\n", static_cast<unsigned>(w),
                             static_cast<unsigned>(g), static_cast<unsigned>(o), static_cast<unsigned>(c), result ? "oui" : "non");
        if (ties.empty()) return HeuristicBot::choose_bid(board, real, me, rng);
        return ties[rng.below(static_cast<std::uint32_t>(ties.size()))];
    }

    /// Au début de notre tour : un joueur qui passe après nous gagne-t-il à son tour, et l'achat d'une créature de
    /// la piste l'en empêche-t-il ? Alors on l'achète d'abord (c'est ce que l'enchère a supposé, `auction_leaf`).
    std::optional<Action> deny_win(const Board& board, const State& state, PlayerId me, std::uint64_t seed) {
        const auto turn = std::tuple{state.cycle, me, state.action_cursor};
        if (turn == deny_turn_) return std::nullopt;
        deny_turn_ = turn;
        if (state.battle.kind != BattleKind::none || state.pending_metropolis != 0 || state.pending_clear_track != 0) return std::nullopt;
        auction_seed_ = seed;
        auction_wins_.clear();
        for (std::size_t slot = state.action_cursor + 1U; slot < state.action_order.size(); ++slot) {
            if (state.action_order[slot].player == me || state.action_order[slot].god == God::apollo) continue;
            if (!auction_wins(board, state, slot, Creature::none)) continue;
            for (const Action& action : *list_) {
                if (action.kind() != ActionKind::buy_creature) continue;
                const Creature creature = state.creature_track[action.get<BuyCreature>().slot];
                if (creature != Creature::none && !auction_wins(board, state, slot, creature)) return action;
            }
        }
        return std::nullopt;
    }
    std::tuple<std::uint16_t, PlayerId, std::uint8_t> deny_turn_{};

    std::vector<std::unique_ptr<ActionList>> auction_lists_;  // une liste de coups par profondeur
    std::vector<std::tuple<PlayerId, God, std::uint16_t, Creature, bool>> auction_wins_;
    std::uint64_t auction_seed_ = 0;

    /// Apollon tôt dans les offrandes, à 4 et 5 joueurs : chaque adversaire qui mise encore après nous a un dieu
    /// de moins à disputer, donc moins cher (remarque d'un joueur humain : « ça donne les dieux super pas chers
    /// aux autres »). 2 PO par adversaire au-delà du premier. Les bots exploitent mal un dieu bon marché :
    /// l'arène ne mesure pas ce coût, d'où un réglage à la main.
    double apollo_gift(const State& state, PlayerId me) const {
        if (state.player_count < apollo_players()) return 0.0;
        unsigned waiting = 0;
        for (PlayerId other = 1; other <= state.player_count; ++other) {
            if (other == me) continue;
            bool placed = std::ranges::find(state.apollo_order, other) != state.apollo_order.end();
            for (const Bid& b : state.bids) placed = placed || b.player == other;
            waiting += placed ? 0U : 1U;
        }
        return waiting > 1 ? 2.0 * weights_.gold * (waiting - 1U) : 0.0;
    }

    /// Nombre de joueurs à partir duquel Apollon est retenu (`apollo_gift`, dieu libre utile) : 4, ou 3 avec
    /// kPlanApollo3 (partie humaine à 3 du 17/12 : les humains misent là où le bot prend Apollon, et le réseau
    /// leur donne raison, +5 points en moyenne sur 15 cas).
    unsigned apollo_players() const { return (plan_ & kPlanApollo3) != 0 ? 3U : 4U; }

    /// Probabilité de garder la mise : chaque adversaire qui a encore un pion à poser et l'or pour surenchérir
    /// le fait si, à ses propres yeux (`bid_score`, évaluation à la main), surenchérir vaut mieux que sa
    /// meilleure autre mise ; une comparaison adoucie (écart en points d'évaluation).
    double hold_chance(const Board& board, const State& state, PlayerId me, const PlaceBid& bid) const {
        State placed = state;
        placed.bids[static_cast<std::size_t>(bid.god)] = Bid{me, bid.amount};
        const unsigned discs = state.player_count == 2 ? 2U : 1U;
        double hold = 1.0;
        for (PlayerId other = 1; other <= state.player_count; ++other) {
            if (other == me) continue;
            unsigned used = 0;
            for (const Bid& b : state.bids) used += b.player == other ? 1U : 0U;
            for (const PlayerId p : state.apollo_order) used += p == other ? 1U : 0U;
            if (used >= discs) continue;
            const auto over = static_cast<std::uint8_t>(bid.amount + 1U);
            if (state.player(other).gold < offering_cost(state.player(other), over)) continue;
            const double outbid = bid_score(board, placed, PlaceBid{.player = other, .god = bid.god, .amount = over}, weights_);
            double alternative = bid_score(board, placed, PlaceBid{.player = other, .god = God::apollo, .amount = 0}, weights_);
            for (const God god : state.gods_visible) {
                if (god == bid.god || god == God::apollo) continue;
                const Bid& held = placed.bids[static_cast<std::size_t>(god)];
                const auto amount = static_cast<std::uint8_t>(held.player == 0 ? 1U : held.amount + 1U);
                if (state.player(other).gold < offering_cost(state.player(other), amount)) continue;
                alternative = std::max(alternative, bid_score(board, placed, PlaceBid{.player = other, .god = god, .amount = amount}, weights_));
            }
            hold *= 1.0 / (1.0 + std::exp(outbid - alternative));
        }
        return hold;
    }

    /// Risques d'une fin de tour (bot « plan », drapeau 8), par facteurs, sans simuler les adversaires
    /// (idée d'un joueur humain : chercher activement les risques, les estimer, les pondérer). Pour chacune de
    /// nos îles : sa défense (troupes, Minotaure, +1 par Forteresse ou Métropole) ; pour chaque adversaire,
    /// la plus forte attaque possible :
    /// - par un pont de flottes (`reachable_islands` : une armée à lui reliée à l'île par ses flottes, dont le
    ///   navire posé entre son île et la nôtre), s'il obtient Arès (chance 1/2 avec de quoi miser, 1/4 sinon),
    ///   avec les troupes qu'Arès lui laisse recruter ;
    /// - par Pégase (sa plus grosse armée, n'importe où), s'il est sur la piste (ou la Chimère avec Pégase en
    ///   défausse) et payable, ou en pioche (chance de sortir 2 / cartes en pioche) ; Chiron sur l'île l'arrête.
    /// Chance de prendre l'île : logistique de l'écart attaque − défense. Perte : notre jugement si l'île passe à
    /// cet adversaire (une Métropole pèse bien plus qu'un rocher vide). Risque : somme sur nos îles de la perte
    /// fois la chance qu'au moins un adversaire la prenne.
    double risk(const Board& board, const State& end, PlayerId me, std::uint64_t) {
        const double now = judge(board, end, me);
        const auto troops_of = [&](IslandId island, PlayerId who) {
            const UnitStack stack = end.troops[island];
            return stack.owner() == who ? static_cast<unsigned>(stack.count()) : 0U;
        };
        // Pégase : visible et payable par qui ? sinon chance qu'il sorte bientôt.
        std::array<bool, kMaxPlayers + 1> pegasus_buyable{};
        bool pegasus_visible = false;
        const bool pegasus_discarded = end.creature_discard.contains(Creature::pegasus);
        for (std::uint8_t slot = 0; slot < end.creature_track.size(); ++slot) {
            const Creature card = end.creature_track[slot];
            if (card != Creature::pegasus && !(card == Creature::chimera && pegasus_discarded)) continue;
            pegasus_visible = true;
            for (PlayerId who = 1; who <= end.player_count; ++who) {
                if (end.player(who).gold >= creature_cost(board, end, who, slot)) pegasus_buyable[who] = true;
            }
        }
        const double pegasus_soon =
            !pegasus_visible && end.creature_draw.contains(Creature::pegasus) && !end.creature_draw.empty()
                ? std::min(0.5, 2.0 / static_cast<double>(end.creature_draw.size()))
                : 0.0;

        double total = 0.0;
        for (const IslandId island : board.island_ids) {
            if (end.island_owner[island] != me) continue;
            const auto& slots = end.buildings[island];
            const double defense = troops_of(island, me) + minotaur_units(end, island, me) +
                                   static_cast<double>(std::ranges::count(slots, Building::fortress) +
                                                       std::ranges::count(slots, Building::metropolis));
            const bool chiron = figurine_on(end, Creature::chiron, island) != nullptr;
            double safe = 1.0;   // chance que personne ne la prenne
            PlayerId taker = 0;  // l'adversaire le plus dangereux, pour estimer la perte
            double worst = 0.0;
            for (PlayerId other = 1; other <= end.player_count; ++other) {
                if (other == me) continue;
                const unsigned gold = end.player(other).gold;
                unsigned bridged = 0;
                unsigned biggest = 0;
                for (const IslandId from : board.island_ids) {
                    const unsigned army = troops_of(from, other);
                    if (army == 0) continue;
                    biggest = std::max(biggest, army);
                    if (((reachable_islands(board, end, other, from) >> island) & 1U) != 0) bridged = std::max(bridged, army);
                }
                const auto win = [&](double attack) { return attack <= 0.0 ? 0.0 : 1.0 / (1.0 + std::exp(-(attack - defense - 0.5))); };
                double chance = 0.0;
                if (bridged > 0) {
                    const double recruits = std::min(2.0, std::floor(static_cast<double>(gold) / 2.0));
                    chance = std::max(chance, (gold >= 2 ? 0.5 : 0.25) * win(bridged + recruits));
                }
                if (!chiron && biggest > 0) {
                    const double pegasus = pegasus_buyable[other] ? 0.7 : (gold >= 2 ? pegasus_soon : 0.0);
                    chance = std::max(chance, pegasus * win(biggest));
                }
                safe *= 1.0 - chance;
                if (chance > worst) {
                    worst = chance;
                    taker = other;
                }
            }
            if (taker == 0) continue;
            State lost = end;
            lost.island_owner[island] = taker;
            lost.troops[island] = UnitStack(taker, 1);
            const double loss = std::max(0.0, now - judge(board, lost, me));
            total += (1.0 - safe) * loss;
        }
        return total;
    }

    /// Recherche élargie (bot « plan ») : tant que la suivante, estimée d'après le coût de la précédente,
    /// tient dans le budget d'opérations. Indépendant de la machine : même budget, même coup.
    template <typename Finalists, typename P>
    P deepen(const Board& board, const State& state, PlayerId me, std::uint64_t seed, bool replaces, Finalists& finals,
             P plan) {
        static constexpr std::array<std::pair<unsigned, unsigned>, 6> kSteps{
            {{8, 8}, {12, 10}, {16, 12}, {24, 14}, {32, 16}, {48, 18}}};
        unsigned width = width_;
        unsigned depth = depth_;
        std::uint64_t last = std::max<std::uint64_t>(ops_, 1);
        for (const auto& [next_width, next_depth] : kSteps) {
            if (next_width <= width) continue;
            const double predicted =
                static_cast<double>(last) * (next_width * next_depth) / static_cast<double>(width * depth);
            if (static_cast<double>(ops_) + predicted > static_cast<double>(budget_)) break;
            Finalists more;
            const std::uint64_t before = ops_;
            plan = search(board, state, me, seed, next_width, next_depth, replaces, finalists_ > 0 ? &more : nullptr);
            finals.swap(more);
            last = std::max<std::uint64_t>(ops_ - before, 1);
            width = next_width;
            depth = next_depth;
        }
        return plan;
    }

    /// Le tour adverse du veto, joué par la même recherche en faisceau (de son point de vue) : elle voit les
    /// conquêtes, Pégase et les créatures, que l'heuristique à un coup rate. Combats : l'heuristique.
    void play_turn(const Board& board, State& state, PlayerId who, std::uint64_t seed) override {
        for (unsigned step = 0; step < 40 && state.phase == Phase::actions; ++step) {
            const PlayerId current = current_player(state);
            Action move = (*list_)[0];
            if (state.battle.kind != BattleKind::none || state.pending_metropolis != 0 || current != who) {
                if (current == who || state.battle.kind != BattleKind::none || state.pending_metropolis != 0) {
                    Pcg32Rng rng(seed + step);
                    move = opponents_.choose(board, state, rng);
                } else {
                    break;
                }
            } else {
                move = search(board, state, who, seed + step, width_, depth_, true, nullptr).first;
                if (move.kind() == ActionKind::end_turn) break;
            }
            Pcg32Rng dice(seed + step);
            NullSink sink;
            ++ops_;
            if (apply(board, state, move, dice, sink) != ErrorCode::ok) break;
        }
    }

private:
    struct Finalist {
        State state;
        Action first;
        double score;
        std::uint64_t hash;
        bool done;
    };
    struct Plan {
        Action first;
        double score;
    };

    /// Recherche en faisceau sur le reste du tour ; renvoie la première action de la meilleure séquence et
    /// son score. `replaces` : les remplacements de créature sont essayés (jugés en moyenne sur la pioche).
    Plan search(const Board& board, const State& state, PlayerId me, std::uint64_t seed, unsigned width, unsigned depth_max,
                bool replaces, std::vector<Finalist>* finals) {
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
            std::uint8_t sample;  // kNoSample : un seul tirage ; sinon le tirage représentatif du combat
        };
        std::vector<Node> beam;
        beam.push_back({state, (*list_)[0], false});

        // Terminer le tour tout de suite est toujours possible : c'est la référence à battre.
        double best_score = -std::numeric_limits<double>::infinity();
        Action best = (*list_)[0];
        std::vector<Candidate> candidates;
        std::vector<Node> next_beam;
        ActionList& actions = *search_list_;

        for (unsigned depth = 1; depth <= depth_max && !beam.empty(); ++depth) {
            candidates.clear();
            for (std::size_t index = 0; index < beam.size(); ++index) {
                const Node& node = beam[index];
                bot_actions(board, node.state, actions);
                for (const Action& action : actions) {
                    const bool replace = action.kind() == ActionKind::replace_creature;
                    if (replace && !replaces) continue;
                    if (depth == 1 && moved_again(node.state, me, action)) continue;
                    State next = node.state;
                    Pcg32Rng dice(seed);
                    NullSink sink;
                    ++ops_;
                    if (apply(board, next, action, dice, sink) != ErrorCode::ok) continue;
                    // Après un remplacement, la carte tirée n'est qu'une supposition : on ne prolonge pas la
                    // séquence (on rechoisira une fois la vraie carte connue).
                    double score = 0.0;
                    std::uint8_t sample = kNoSample;
                    if (!replace && (plan_ & kPlanOdds) != 0 && rolls_dice(board, node.state, action, next, seed)) {
                        sample = odds(board, node.state, action, me, seed, next, score);
                    } else {
                        score = replace ? judge_replace(board, node.state, action, me, seed) : judge(board, next, me);
                    }
                    const bool done = next.phase != Phase::actions || current_player(next) != me;
                    const std::uint64_t hash = hash_of(next);
                    candidates.push_back({index, action, score, hash, done || replace, candidates.size(), sample});
                    if (finals != nullptr && (done || depth == depth_max)) {
                        finals->push_back({next, node.has_first ? node.first : action, score, hash, done});
                    }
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
                if (next_beam.size() >= width) break;
                if (candidate.done) continue;
                if (std::find(seen.begin(), seen.end(), candidate.hash) != seen.end()) continue;
                seen.push_back(candidate.hash);
                Node node{beam[candidate.parent].state, candidate.action, true};
                if (beam[candidate.parent].has_first) node.first = beam[candidate.parent].first;
                if (candidate.sample != kNoSample) {
                    (void)outcome(board, beam[candidate.parent].state, candidate.action, seed, candidate.sample, node.state);
                } else {
                    Pcg32Rng dice(seed);
                    NullSink sink;
                    ++ops_;
                    (void)apply(board, node.state, candidate.action, dice, sink);
                }
                next_beam.push_back(node);
            }
            beam.swap(next_beam);
        }
        if (best_score == -std::numeric_limits<double>::infinity()) best_score = judge(board, state, me);
        return {best, best_score};
    }

    /// Combats jugés sur les dés (kPlanOdds) : un seul tirage fait croire aux bonnes séries (la recherche
    /// garde le coup que ce tirage-là favorise). Un coup dont l'issue dépend des dés est joué sur
    /// kOddsSamples tirages, combat mené à son terme (décisions de chacun : l'heuristique), et jugé sur la
    /// moyenne ; la séquence continue depuis le tirage le plus proche de cette moyenne.
    static constexpr unsigned kOddsSamples = 6;
    static constexpr std::uint8_t kNoSample = 0xFF;

    /// L'issue de `action` dépend-elle des dés ? (`next` : son issue avec `seed`.)
    bool rolls_dice(const Board& board, const State& from, const Action& action, const State& next, std::uint64_t seed) {
        const ActionKind kind = action.kind();
        if (kind != ActionKind::move_troops && kind != ActionKind::move_fleets && kind != ActionKind::buy_creature) return false;
        if (next.battle.kind != BattleKind::none) return true;
        State other = from;
        Pcg32Rng dice(seed + 7919ULL);
        NullSink sink;
        ++ops_;
        if (apply(board, other, action, dice, sink) != ErrorCode::ok) return false;
        return hash_of(other) != hash_of(next);
    }

    /// Le tirage `k` de `action`, combat mené à son terme.
    bool outcome(const Board& board, const State& from, const Action& action, std::uint64_t seed, unsigned k, State& out) {
        out = from;
        Pcg32Rng dice(seed + 7919ULL * k);
        NullSink sink;
        ++ops_;
        if (apply(board, out, action, dice, sink) != ErrorCode::ok) return false;
        for (unsigned guard = 0; guard < 40 && out.battle.kind != BattleKind::none && out.phase == Phase::actions; ++guard) {
            Pcg32Rng thinking(seed + guard);
            const Action decision = opponents_.choose(board, out, thinking);
            ++ops_;
            if (apply(board, out, decision, dice, sink) != ErrorCode::ok) break;
        }
        return true;
    }

    /// Moyenne des tirages dans `score`, le tirage représentatif dans `next` ; renvoie son numéro.
    std::uint8_t odds(const Board& board, const State& from, const Action& action, PlayerId me, std::uint64_t seed, State& next,
                      double& score) {
        std::array<double, kOddsSamples> values{};
        std::array<bool, kOddsSamples> ok{};
        double total = 0.0;
        unsigned count = 0;
        State sample;
        for (unsigned k = 0; k < kOddsSamples; ++k) {
            if (!outcome(board, from, action, seed, k, sample)) continue;
            values[k] = judge(board, sample, me);
            ok[k] = true;
            total += values[k];
            ++count;
        }
        score = count > 0 ? total / count : judge(board, next, me);
        unsigned pick = 0;
        double gap = std::numeric_limits<double>::infinity();
        for (unsigned k = 0; k < kOddsSamples; ++k) {
            if (ok[k] && std::abs(values[k] - score) < gap) {
                gap = std::abs(values[k] - score);
                pick = k;
            }
        }
        if (count > 0) (void)outcome(board, from, action, seed, pick, next);
        return static_cast<std::uint8_t>(pick);
    }

    /// Faut-il faire tourner une case de la piste (Zeus), et laquelle ? Pour chaque case, on cherche le
    /// meilleur tour possible si telle carte de la pioche y apparaissait (V(c), même recherche que pour le
    /// tour sans rotation, réservée aux cartes qu'une recherche courte juge intéressantes). Les tirages suivants sont supposés indépendants, chaque rotation coûte 1 PO
    /// (δ : ce que vaut 1 PO pour l'évaluation), et on tourne tant que la case reste achetable. Arrêt
    /// optimal : W(n) = E[max(V(c) − (n−1)δ, W(n+1))], W(N) = E[V(c)] − (N−1)δ. On tourne si W(1) bat le
    /// meilleur tour sans rotation (`stop`). La décision est reprise après chaque carte réellement tirée.
    std::optional<std::uint8_t> rotation_slot(const Board& board, const State& state, PlayerId me, std::uint64_t seed,
                                              double stop) {
        const unsigned gold = state.player(me).gold;
        if (gold < 1) return std::nullopt;
        const bool from_draw = !state.creature_draw.empty();
        const auto& pool = from_draw ? state.creature_draw : state.creature_discard;
        if (pool.empty()) return std::nullopt;
        std::array<unsigned, kCreatureCount> counts{};
        for (const Creature c : pool) ++counts[static_cast<std::size_t>(c)];

        State poorer = state;
        poorer.player(me).gold = static_cast<std::uint16_t>(gold - 1U);
        const double delta = std::max(0.0, judge(board, state, me) - judge(board, poorer, me));

        double best_value = stop + 1e-6;
        std::optional<std::uint8_t> best_slot;
        for (const Action& action : *list_) {
            if (action.kind() != ActionKind::replace_creature) continue;
            const std::uint8_t slot = action.get<ReplaceCreature>().slot;
            if (state.creature_track[slot] == Creature::none) continue;
            std::vector<std::pair<double, unsigned>> values;  // V(c), nombre d'exemplaires
            unsigned rotations = 1;
            const auto drawn_state = [&](Creature drawn) {
                State seen = state;
                auto& from = from_draw ? seen.creature_draw : seen.creature_discard;
                for (std::size_t i = 0; i < from.size(); ++i) {
                    if (from[i] == drawn) {
                        from.erase(i);
                        break;
                    }
                }
                seen.creature_discard.push_back(seen.creature_track[slot]);
                seen.creature_track[slot] = drawn;
                seen.player(me).gold = static_cast<std::uint16_t>(gold - 1U);
                return seen;
            };
            // Une créature dont on ne veut pas vaut le « plancher » : le meilleur tour avec la case vidée et 1 PO
            // de moins (rien n'oblige à l'acheter). Une créature trop chère vaut le plancher sans recherche ; les
            // autres sont triées par une recherche courte, et seules les `kRotationFull` meilleures qui battent le
            // plancher court reçoivent la recherche complète. Sans créature prometteuse, toutes valent le
            // plancher, qui ne bat pas le tour sans rotation (moins d'or, une case de moins) : case écartée.
            const State empty = drawn_state(Creature::none);
            const double cheap_floor = search(board, empty, me, seed, kCheapWidth, kCheapDepth, false, nullptr).score;
            std::vector<std::pair<double, std::size_t>> hopeful;  // gain court, créature
            for (std::size_t c = 0; c < kCreatureCount; ++c) {
                if (counts[c] == 0) continue;
                const State seen = drawn_state(static_cast<Creature>(c));
                const unsigned price = creature_cost(board, seen, me, slot);
                if (gold > price) rotations = std::max(rotations, gold - price);
                if (price > gold - 1U) continue;
                const double gain = search(board, seen, me, seed, kCheapWidth, kCheapDepth, false, nullptr).score - cheap_floor;
                if (gain > 1e-9) hopeful.emplace_back(gain, c);
            }
            if (hopeful.empty()) continue;
            std::sort(hopeful.begin(), hopeful.end(), std::greater<>{});
            if (hopeful.size() > kRotationFull) hopeful.resize(kRotationFull);
            const double floor = search(board, empty, me, seed, width_, depth_, false, nullptr).score;
            unsigned rest = static_cast<unsigned>(pool.size());
            for (const auto& [gain, c] : hopeful) {
                const State seen = drawn_state(static_cast<Creature>(c));
                values.emplace_back(std::max(floor, search(board, seen, me, seed, width_, depth_, false, nullptr).score), counts[c]);
                rest -= counts[c];
            }
            if (rest > 0) values.emplace_back(floor, rest);
            const double total = static_cast<double>(pool.size());
            double w = 0.0;
            for (const auto& [v, n] : values) w += n * v;
            w = w / total - (rotations - 1U) * delta;
            for (unsigned k = rotations - 1U; k >= 1U; --k) {
                double next = 0.0;
                for (const auto& [v, n] : values) next += n * std::max(v - (k - 1U) * delta, w);
                w = next / total;
            }
            if (w > best_value) {
                best_value = w;
                best_slot = slot;
            }
        }
        return best_slot;
    }

    static constexpr unsigned kCheapWidth = 2;
    static constexpr unsigned kCheapDepth = 3;
    static constexpr std::size_t kRotationFull = 3;

    std::unique_ptr<ActionList> search_list_ = std::make_unique<ActionList>();
    unsigned width_;
    unsigned depth_;
    unsigned finalists_;   // combien de fins de tour on regarde jusqu'à notre tour suivant (0 : aucune)
    unsigned reply_width_;  // tours adverses de la simulation : recherche reply_width_ × reply_depth_ (0 : heuristique)
    unsigned reply_depth_;
    unsigned samples_;  // simulations des tours adverses par fin de tour (on fait la moyenne)

public:
    static constexpr unsigned kPlanDeepen = 1;   // recherche élargie jusqu'au budget d'opérations
    static constexpr unsigned kPlanBids = 2;     // offrandes jugées en jouant le tour de chaque dieu
    static constexpr unsigned kPlanHorizon = 4;  // fins de tour jugées après notre tour suivant
    static constexpr unsigned kPlanRisk = 8;     // risques cherchés, estimés et pondérés (attaques adverses)
    static constexpr unsigned kPlanOdds = 32;    // combats jugés en moyenne sur plusieurs tirages de dés
    static constexpr unsigned kPlanApollo3 = 64; // Apollon retenu dès 3 joueurs (sinon dès 4)
    static constexpr unsigned kPlanBidRisk = 16; // offrandes : le tour simulé compte aussi le risque évité
    static constexpr unsigned kPlanAuction = 128; // offrandes : recherche dans l'enchère (max-n), jugée par le réseau
    /// Bot « plan » : `budget` opérations (coups appliqués dans les recherches) par décision, sans dépendre de
    /// la machine ; `flags` : combinaison de kPlan*.
    void set_plan(unsigned budget, unsigned flags) {
        budget_ = budget;
        plan_ = flags;
    }

private:
    unsigned budget_ = 0;
    unsigned plan_ = 0;
    std::uint64_t ops_ = 0;  // coups appliqués par les recherches (compteur du budget)
    HeuristicBot opponents_;  // joue les tours des autres (et nos offrandes) dans la simulation, sans réseau (vitesse)
    ActionList scratch_;

    /// Reprend les `finalists_` meilleures fins de séquence, termine notre tour si besoin, fait jouer
    /// les autres par l'heuristique jusqu'à notre prochain tour (offrandes comprises), et juge la
    /// position à ce moment : tous les finalistes sont comparés au même point du jeu.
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
            if (!finalist.done) {  // fin de profondeur : on termine le tour
                legal_actions(board, after, scratch_);
                bool ended = false;
                for (const Action& action : scratch_) {
                    if (action.kind() != ActionKind::end_turn) continue;
                    ended = apply(board, after, action, dice, sink) == ErrorCode::ok;
                    break;
                }
                if (!ended) continue;
            }
            double value = 0.0;
            for (unsigned k = 0; k < samples_; ++k) {
                Pcg32Rng sample_dice = dice;
                if (k > 0) sample_dice = Pcg32Rng(seed + 7919ULL * k);  // autres dés pour les tours adverses
                value += after_replies(board, after, me, sample_dice, rng);
            }
            value /= samples_;
            if ((plan_ & kPlanRisk) != 0) value -= risk(board, after, me, seed);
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
            const PlayerId current = current_player(state);
            if (state.phase == Phase::actions && current == me) break;
            // Avec `reply_width_`, l'adversaire joue son tour par une petite recherche jugée par le réseau, de son
            // point de vue ; offrandes, combats et Métropoles restent à l'heuristique.
            const bool searched = reply_width_ > 0 && state.phase == Phase::actions &&
                                  state.battle.kind == BattleKind::none && state.pending_metropolis == 0;
            const Action action = searched ? search(board, state, current, thinking.next(), reply_width_, reply_depth_, true, nullptr).first
                                           : opponents_.choose(board, state, thinking);
            ++ops_;
            if (apply(board, state, action, dice, sink) != ErrorCode::ok) break;
        }
        // Horizon de deux tours : notre tour suivant, joué par la recherche, avant de juger (un pont de flottes
        // pour Arès, une garnison avant le retour de Pégase deviennent visibles).
        if ((plan_ & kPlanHorizon) != 0 && state.phase == Phase::actions && current_player(state) == me) {
            play_turn(board, state, me, thinking.next());
        }
        return judge(board, state, me);
    }

    static std::uint64_t hash_of(const State& state) {
        // `State` n'a aucun octet de remplissage (static_assert dans state.hpp) : ses octets suffisent
        return std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(&state), sizeof(State)));
    }
};

constexpr std::array<std::string_view, 4> kNames{"random", "heuristic", "beam", "look"};  // `plan` : trop lent pour les tests de toutes les parties

}  // namespace

std::unique_ptr<Bot> make_heuristic_bot(const Weights& weights, std::shared_ptr<const ValueNet> net) {
    return std::make_unique<HeuristicBot>(weights, std::move(net));
}

std::unique_ptr<Bot> make_beam_bot(unsigned width, unsigned depth, const Weights& weights, unsigned finalists,
                                   std::shared_ptr<const ValueNet> net, unsigned reply_width, unsigned reply_depth,
                                   unsigned samples) {
    return std::make_unique<BeamBot>(width, depth, finalists, weights, std::move(net), reply_width, reply_depth,
                                     std::max(1U, samples));
}

/// `plan:BUDGET` ou `plan:BUDGET:DRAPEAUX` : `look` qui pense plus, avec un budget d'opérations par décision
/// (indépendant de la machine). Drapeaux (défaut 3, le meilleur mesuré) : 1 recherche élargie, 2 offrandes
/// simulées, 4 horizon de deux tours, 8 risques pondérés, 16 risque compté dans les offrandes, 32 combats jugés en moyenne sur les dés, 64 Apollon retenu dès 3 joueurs. `plan` seul : `plan:100000:3`.
/// `plan:BUDGET:DRAPEAUX:RL:RP[:S]` : les tours adverses des finalistes sont joués par une recherche RL x RP jugée
/// par le réseau de leur point de vue (comme `beam`), moyenne sur S simulations (défaut 1).
std::unique_ptr<Bot> parse_plan(std::string_view text, const Weights& weights, const std::shared_ptr<const ValueNet>& net) {
    std::array<unsigned, 5> numbers{0, 3, 0, 0, 1};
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
    if (numbers[1] == 0 || numbers[1] > 255) return nullptr;
    if (count == 3 || numbers[2] > 32 || numbers[3] > 16 || (numbers[2] > 0) != (numbers[3] > 0)) return nullptr;
    if (numbers[4] == 0 || numbers[4] > 16) return nullptr;
    auto bot = std::make_unique<BeamBot>(6, 6, 6, weights, net, numbers[2], numbers[3], numbers[4]);
    bot->set_plan(numbers[0], numbers[1]);
    return bot;
}

/// `LARGEUR:PROFONDEUR` ou `LARGEUR:PROFONDEUR:FINALISTES` (les trois, des entiers > 0 ; le dernier peut valoir 0).
std::unique_ptr<Bot> parse_beam(std::string_view text, const Weights& weights, const std::shared_ptr<const ValueNet>& net) {
    std::array<unsigned, 6> numbers{0, 0, 0, 0, 0, 1};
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
    if (count < 2 || count == 4 || numbers[0] == 0 || numbers[1] == 0) return nullptr;
    if (numbers[3] > 0 && numbers[4] == 0) return nullptr;
    if (numbers[5] == 0) return nullptr;
    return make_beam_bot(numbers[0], numbers[1], weights, numbers[2], net, numbers[3], numbers[4], numbers[5]);
}

std::unique_ptr<Bot> make_bot(std::string_view full_name) {
    // nom[@poids.json][#réseau.bin]
    std::shared_ptr<const ValueNet> net;
    std::string_view rest = full_name;
    if (const std::size_t hash = rest.find('#'); hash != std::string_view::npos) {
        auto loaded = ValueNet::load(std::filesystem::path(std::string(rest.substr(hash + 1))));
        if (!loaded) return nullptr;
        net = *loaded;
        rest = rest.substr(0, hash);
    }
    Weights weights;
    std::string_view name = rest;
    if (const std::size_t at = rest.find('@'); at != std::string_view::npos) {
        const auto loaded = load_weights(std::filesystem::path(std::string(rest.substr(at + 1))));
        if (!loaded) return nullptr;
        weights = *loaded;
        name = rest.substr(0, at);
    }
    if (name == "random") return net ? nullptr : std::make_unique<RandomBot>();
    if (name == "heuristic") return make_heuristic_bot(weights, net);
    if (name == "beam") return make_beam_bot(6, 6, weights, 0, net);
    if (name == "look") return make_beam_bot(6, 6, weights, 6, net);
    if (name.starts_with("beam:")) return parse_beam(name.substr(5), weights, net);
    if (name == "plan") return parse_plan("100000", weights, net);
    if (name.starts_with("plan:")) return parse_plan(name.substr(5), weights, net);
    return nullptr;
}

std::span<const std::string_view> bot_names() { return kNames; }

void set_auction_trace(bool on) { g_auction_trace = on; }

}  // namespace iraklia::bots
