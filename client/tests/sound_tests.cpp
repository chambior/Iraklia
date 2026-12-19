// Sounds (1.0.6): catalog, coin bursts, sequences and event sounds (no sound card needed).
#include "sound_plan.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

using namespace iraklia::snd;
using nlohmann::json;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

namespace {
bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
std::vector<std::string> ids(const std::vector<Cue>& cues) {
    std::vector<std::string> v;
    for (const auto& c : cues) v.push_back(c.id);
    return v;
}
int count(const std::vector<Cue>& cues, const std::string& id) {
    int n = 0;
    for (const auto& c : cues) n += c.id == id;
    return n;
}
}  // namespace

int main() {
    // Catalog: unique ids, toasts muted by default, 3 coins, 2 dice, 4 cards.
    {
        std::set<std::string_view> seen;
        for (const auto& s : kSounds) CHECK(seen.insert(s.id).second);
        CHECK(kCategoryDefaults[static_cast<int>(Category::toasts)] == 0.f);
        CHECK(kCategoryDefaults[static_cast<int>(Category::voices)] == 0.5f);
        CHECK(default_sound_volume("turn_start") == 0.6f && default_sound_volume("ui_hover") == 0.05f);
        CHECK(find_sound("toast_open")->category == Category::toasts && find_sound("toast_close")->category == Category::toasts);
        CHECK(find_sound("coin")->variants == 3 && find_sound("dice")->variants == 2 && find_sound("card")->variants == 4);
        CHECK(find_sound("coin")->pitch_jitter > 0.f && find_sound("kraken_move") && find_sound("kraken_eat"));
        CHECK(find_sound("absent") == nullptr);
        // Displayed names follow the language; kCategoryNames (prefs keys) do not (1.1.1).
        CHECK(std::string(category_label(Category::game)) == "Jeu" && std::string(sound_label(*find_sound("turn_start"))) == "C'est à vous");
        iraklia::i18n::set_lang(iraklia::i18n::Lang::en);
        CHECK(std::string(category_label(Category::game)) == "Game" && std::string(kCategoryNames[2]) == "Jeu");
        CHECK(std::string(group_label(*find_sound("coin"))) == "Gold and track" && std::string(sound_label(*find_sound("turn_start"))) == "Your turn");
        for (const auto& s : kSounds) {  // every group and label has its English (the catalog check cannot see table texts)
            CHECK(iraklia::i18n::en_entry(s.group) != nullptr);
            CHECK(iraklia::i18n::en_entry(s.label) != nullptr);
        }
        for (int c = 0; c < kCategories; ++c) CHECK(iraklia::i18n::en_entry(kCategoryNames[static_cast<std::size_t>(c)]) != nullptr);
        iraklia::i18n::set_lang(iraklia::i18n::Lang::fr);
        for (const char* c : {"griffin", "kraken", "minotaur", "chiron", "medusa", "polyphemus", "siren", "pegasus", "giant", "chimera",
                              "cyclops", "sphinx", "sylph", "harpy", "fates", "satyr", "dryad"})
            CHECK(find_sound(std::string("creature_") + c));  // all 17 creatures have a cry
        for (const char* g : {"zeus", "poseidon", "ares", "athena", "apollo"}) CHECK(find_sound(god_signature(g)));
    }
    // Muted by default: god signatures, Priest, Philosopher (can be re-enabled); the rest on.
    {
        for (const char* id : {"god_zeus", "god_poseidon", "god_ares", "god_athena", "god_apollo", "priest", "philosopher", "bid_outbid"}) {
            CHECK(!on_by_default(id));
            CHECK(find_sound(id));  // kept in the catalog
        }
        CHECK(on_by_default("coin") && on_by_default("troop_recruit") && on_by_default("ui_click"));
        CHECK(near(default_sound_volume("ui_hover"), 0.05f) && default_sound_volume("ui_click") == 1.f);  // hover at 5%
    }
    // Burst: 100 ms up to 10 sounds, then towards 66 ms at 30 sounds (30 sounds in 2 s), 66 ms beyond.
    {
        CHECK(burst_times(0).empty());
        CHECK(burst_times(1) == std::vector<float>{0.f});
        CHECK(near(burst_interval(1), 0.1f) && near(burst_interval(10), 0.1f));
        CHECK(near(burst_interval(20), 0.083f) && near(burst_interval(30), 0.066f) && near(burst_interval(60), 0.066f));
        for (int n = 11; n <= 30; ++n) CHECK(burst_interval(n) < burst_interval(n - 1));
        const auto thirty = burst_times(30);
        CHECK(thirty.size() == 30 && near(thirty.back(), 29 * 0.066f) && thirty.back() < 2.f);
        CHECK(burst_times(40).back() > 2.f);  // beyond 30, the burst exceeds 2 s
        std::vector<Cue> few;
        append_coins(few, 3);
        CHECK(few.size() == 3 && near(few[0].pitch, 1.f) && near(few[1].at, 0.1f) && few[1].from == From::prev_start);
    }
    // Times: burst stepping from the previous sound's start, then the next sound after the whole burst ends.
    {
        std::vector<Cue> cues;
        append_coins(cues, 3);
        cues.push_back({"troop_recruit", 0.f, From::prev_end});
        const auto t = cue_times(cues, [](std::size_t) { return 0.5f; });  // each sound lasts 0.5 s
        CHECK(near(t[0], 0.f) && near(t[1], 0.1f) && near(t[2], 0.2f));
        CHECK(near(t[3], 0.2f + 0.5f));
        const auto silent = cue_times(cues, [](std::size_t) { return 0.f; });  // no files: nothing blocks
        CHECK(near(silent[3], 0.2f));
    }
    // Reshuffle: one card sound per card, at burst pace; discard: one per card, every 180 ms.
    {
        std::vector<Cue> s;
        append_shuffle(s, 14);
        CHECK(count(s, "card") == 14);
        CHECK(near(cue_times(s, [](std::size_t) { return 0.f; }).back(), 13 * burst_interval(14)));
        std::vector<Cue> d;
        append_discard(d, 3);
        CHECK(count(d, "card_discard") == 3 && near(cue_times(d, [](std::size_t) { return 0.f; }).back(), 2 * kDiscardStep));
    }
    // Events.
    {
        Context me{2, "", {}};
        CHECK(ids(event_sounds({{"_", "BidPlaced"}, {"player", 1}, {"god", "zeus"}, {"amount", 4}}, me)) == std::vector<std::string>{"bid_place"});
        // Round income: only one's own; Apollo: everyone.
        CHECK(count(event_sounds({{"_", "IncomeReceived"}, {"player", 2}, {"amount", 5}}, me), "coin") == 5);
        CHECK(event_sounds({{"_", "IncomeReceived"}, {"player", 1}, {"amount", 5}}, me).empty());
        CHECK(count(event_sounds({{"_", "ApolloIncome"}, {"player", 1}, {"amount", 4}}, me), "coin") == 4);
        // Purchase: the coins, then what appears, after the coins end.
        const auto troops = event_sounds({{"_", "Recruited"}, {"player", 1}, {"unit", "troop"}, {"count", 1}, {"cost", 3}}, me);
        CHECK(count(troops, "coin") == 3 && troops.back().id == "troop_recruit" && troops.back().from == From::prev_end);
        const auto free_fleet = event_sounds({{"_", "Recruited"}, {"player", 1}, {"unit", "fleet"}, {"count", 1}, {"cost", 0}}, me);
        CHECK(ids(free_fleet) == std::vector<std::string>{"fleet_recruit"});
        CHECK(event_sounds({{"_", "Recruited"}, {"unit", "priest"}, {"cost", 0}}, me).back().id == "priest");
        CHECK(event_sounds({{"_", "Recruited"}, {"unit", "philosopher"}, {"cost", 4}}, me).back().id == "philosopher");
        const auto built = event_sounds({{"_", "Built"}, {"player", 1}, {"island", 3}, {"building", "port"}, {"cost", 2}}, me);
        CHECK(count(built, "coin") == 2 && built.back().id == "build");
        const auto bought = event_sounds({{"_", "CreatureBought"}, {"player", 1}, {"creature", "harpy"}, {"cost", 2}}, me);
        CHECK(count(bought, "coin") == 2 && bought.back().id == "creature_harpy");
        const auto chimera = event_sounds({{"_", "CreatureBought"}, {"player", 1}, {"creature", "chimera"}, {"cost", 3}}, me);
        CHECK(count(chimera, "coin") == 3 && count(chimera, "creature_chimera") == 0);  // no cry: the replayed creature's instead
        CHECK(kChimeraTear < kChimeraShow && kCardShow > 1.f);
        // Board.
        CHECK(ids(event_sounds({{"_", "TroopsMoved"}, {"origin", 1}, {"destination", 2}}, me)) == std::vector<std::string>{"troop_march"});
        CHECK(event_sounds({{"_", "TroopsMoved"}}, Context{2, "pegasus", {}}).empty());  // Pegasus: its cry is enough
        CHECK(ids(event_sounds({{"_", "FleetsMoved"}}, me)) == std::vector<std::string>{"fleet_sail"});
        CHECK(event_sounds({{"_", "FleetsMoved"}}, Context{2, "sylph", {}}).empty());
        // Battle: at the start, two silent markers (the scene appears, kCombatAppear later the dice roll), and
        // the Minotaur before them; on each assault, the dice then the clash, which reveals the result.
        const auto start = event_sounds({{"_", "BattleStarted"}, {"kind", "sea"}, {"where", json::array({1, 2})}}, me);
        CHECK(ids(start) == (std::vector<std::string>{"", ""}));
        {
            auto lot = start;
            const auto first = event_sounds({{"_", "AssaultResolved"}, {"kind", "sea"}}, me);
            lot.push_back(first[0]);
            lot.back().from = From::prev_end;
            const auto t = cue_times(lot, [](std::size_t) { return 0.f; });
            CHECK(std::abs(t[2] - t[0] - kCombatAppear) < 1e-4f);  // the dice start at the end of the fade
        }
        const Context mino{2, "", {4}};
        CHECK(ids(event_sounds({{"_", "BattleStarted"}, {"kind", "land"}, {"where", 4}}, mino)) == (std::vector<std::string>{"creature_minotaur", "", ""}));
        const auto sea_assault = event_sounds({{"_", "AssaultResolved"}, {"kind", "sea"}}, me);
        CHECK(ids(sea_assault) == (std::vector<std::string>{"dice", "fleet_battle"}));
        CHECK(!sea_assault[0].reveal && sea_assault[1].reveal && sea_assault[1].from == From::prev_end);
        CHECK(ids(event_sounds({{"_", "AssaultResolved"}, {"kind", "land"}}, me)) == (std::vector<std::string>{"dice", "troop_battle"}));
        CHECK(event_sounds({{"_", "FleetsMoved"}}, me)[0].reveal);  // the move shows with the waves
        CHECK(!troops[0].reveal && troops.back().reveal);           // purchase: the coins, then the unit appearing
        CHECK(ids(event_sounds({{"_", "BattleEnded"}, {"kind", "land"}, {"where", 4}, {"winner", 1}}, mino)) == std::vector<std::string>{"minotaur_death"});
        CHECK(event_sounds({{"_", "BattleEnded"}, {"kind", "land"}, {"where", 4}, {"winner", nullptr}}, mino).empty());
        CHECK(ids(event_sounds({{"_", "Retreated"}}, me)) == std::vector<std::string>{"retreat"});
        CHECK(ids(event_sounds({{"_", "MetropolisCreated"}}, me)) == std::vector<std::string>{"metropolis"});
        // Creature effects.
        CHECK(count(event_sounds({{"_", "CreatureEffect"}, {"creature", "griffin"}, {"detail", "7 PO volés au joueur 3 (fortune : 14 PO)"}}, me), "coin") == 7);
        CHECK(count(event_sounds({{"_", "CreatureEffect"}, {"creature", "fates"}, {"detail", "revenus : 5 PO"}}, me), "coin") == 5);
        CHECK(event_sounds({{"_", "IncomeReceived"}, {"player", 2}, {"amount", 5}}, Context{2, "fates", {}}).empty());  // not twice
        const auto eats = event_sounds({{"_", "CreatureEffect"}, {"creature", "kraken"}, {"detail", "Kraken en Hex(x=1, y=2), 2 flotte(s) détruite(s)"}}, me);
        CHECK(ids(eats) == (std::vector<std::string>{"kraken_move", "kraken_eat"}));  // the waves, then the monster on arrival
        CHECK(eats[1].reveal && eats[1].from == From::prev_start && near(eats[1].at, kKrakenGlide));
        const auto moves = event_sounds({{"_", "CreatureEffect"}, {"creature", "kraken"}, {"detail", "Kraken en Hex(x=1, y=2), 0 flotte(s) détruite(s)"}}, me);
        CHECK(moves[0].id == "kraken_move" && moves.back().reveal && near(moves.back().at, kKrakenGlide));
        // Dive and path known (1.0.7): the monster eats on arrival, after surfacing and the two steps.
        const auto walk = event_sounds({{"_", "CreatureEffect"}, {"creature", "kraken"}, {"detail", "Kraken en Hex(x=1, y=2), 1 flotte(s) détruite(s)"},
                                        {"start", {3, 2}}, {"path", {{2, 2}, {1, 2}}}}, me);
        CHECK(near(walk[1].at, kKrakenSurface + 2.f * kKrakenStep));
        CHECK(ids(event_sounds({{"_", "CreatureEffect"}, {"creature", "polyphemus"}, {"detail", "flottes repoussées de l'île 3, 1 détruite(s)"}}, me)) ==
              std::vector<std::string>{"polyphemus_push"});
        CHECK(event_sounds({{"_", "CreatureEffect"}, {"creature", "polyphemus"}, {"detail", "annulé par une autre figurine"}}, me).empty());
        CHECK(event_sounds({{"_", "CreatureEffect"}, {"creature", "medusa"}, {"detail", "figurine posée sur l'île 3"}}, me).empty());
        CHECK(ids(event_sounds({{"_", "TrackReplaced"}}, me)) == std::vector<std::string>{"card_flip"});
        CHECK(ids(event_sounds({{"_", "FigurinesCancelled"}}, me)) == std::vector<std::string>{"figurines_cancel"});
        CHECK(ids(event_sounds({{"_", "GameWon"}, {"winners", json::array({1})}}, me)) == std::vector<std::string>{"victory"});
        CHECK(ids(event_sounds({{"_", "TurnRewound"}}, me)) == std::vector<std::string>{"undo"});
        CHECK(event_sounds({{"_", "OfferingsPaid"}}, me).empty());  // offering coins: during the animation
        CHECK(event_sounds({{"_", "TurnEnded"}}, me).empty());
    }
    // End of bidding at 2 players: two gods, a single payment; each god sounds its price, not the total.
    {
        CHECK(split_payment({5}, 5) == std::vector<int>{5});
        CHECK(split_payment({4, 3}, 7) == (std::vector<int>{4, 3}));
        CHECK(split_payment({4, 3}, 5) == (std::vector<int>{2, 3}));   // 2 Priests: taken off the first god
        CHECK(split_payment({2, 3}, 2) == (std::vector<int>{1, 1}));   // never below 1 while something is left to pay
        CHECK(split_payment({2, 3}, 0) == (std::vector<int>{0, 0}));
        CHECK(split_payment({4, 3}, 9) == (std::vector<int>{4, 3}));   // paid more than the bids: each its own price
    }
    // Reminder: the special recording one time in 100.
    {
        int special = 0;
        for (int roll = 0; roll < 100; ++roll) special += reminder_sound(roll) == "turn_reminder_special";
        CHECK(special == 1);
    }
    std::printf("sound : ok\n");
    return 0;
}
