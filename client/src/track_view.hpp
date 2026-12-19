// Offerings track (gods x bids), Apollo, turn order and the player's reserve.
// Same layout as the physical board: vertical strip left of the board, one god per
// row, bids 1 to 10 then the "+10" box in columns, player's reserve at the bottom. Simple shapes: no asset required.
#pragma once
#include "game_view.hpp"

#include <SFML/Graphics.hpp>

#include <optional>
#include <string>
#include <vector>

namespace iraklia {

constexpr int kTrackLevels = 10;  // a god's boxes 1..10; the "+10" box comes after (clicked k times: +10k)

// Track box: a numbered box (`plus10` false, `amount` = 1..10), a god's "+10" box
// (`plus10` true, `amount` = 0) or Apollo (`god` = "apollo", `amount` = 0).
struct TrackHit { std::string god; int amount = 0; bool plus10 = false; };

// Track box under `p`, if any.
std::optional<TrackHit> track_hit(const GameView& view, sf::FloatRect area, sf::Vector2f p);

// Heading font (god and creature names, reserve); if never called, the current font is used everywhere.
// Illustrations folder (<id>.png: gods and creatures); if never called or no file, simple shapes.
void set_art_dir(const std::string& dir);
// Texture of an illustration or icon (nullptr if missing): for ImGui buttons.
const sf::Texture* art_texture(const std::string& id);
void set_title_font(const sf::Font* font);
// Font for words (Marcellus). Numbers keep the font passed to draw_track (aligned digits).
void set_text_font(const sf::Font* font);

// Creature area, above the gods: 3 cards (cost 4/3/2), draw pile and discard pile.
struct CreatureHit {
    enum class Kind { Slot, Draw, Discard } kind = Kind::Slot;
    int slot = 0;  // 0..2 for Slot
};
std::optional<CreatureHit> creature_hit(sf::FloatRect area, sf::Vector2f p);

// Card gallery overlay (dark veil over the whole window): the discard pile, or the choice
// of the creature the Chimera copies. `enabled` false: card greyed out, not clickable.
struct GalleryCard { std::string id; bool enabled = true; };
// Card rectangles, centered in a window of size `window`, in rows.
std::vector<sf::FloatRect> gallery_layout(sf::Vector2f window, std::size_t count);
std::optional<std::size_t> gallery_hit(sf::Vector2f window, std::size_t count, sf::Vector2f p);
// Tooltips (power of the hovered card) go through hover_spots().
void draw_gallery(sf::RenderTarget& target, sf::Vector2f window, const std::vector<GalleryCard>& cards,
                  std::optional<std::size_t> hover, const std::string& title, const std::string& hint, const sf::Font* font);

// Area of the god rows (Zeus to Apollo) of the track drawn in `area`.
sf::FloatRect gods_area(sf::FloatRect area);
// A god's row (portrait, boxes and helpers; Apollo: its box); empty if the god has no row.
sf::FloatRect god_row(const GameView& view, sf::FloatRect area, const std::string& god);
// Center of the offering pawn placed on `god` (its numbered box), if any; never for Apollo.
std::optional<sf::Vector2f> bid_pawn_center(const GameView& view, sf::FloatRect area, const std::string& god);

// Animation of a recruit in `god`'s helper (main.cpp), box `cell`.
// - `hidden`: the price's first coins already gone (they fly off elsewhere), no longer drawn;
// - `pending`: following coins still drawn on a bought recruit, waiting to leave;
// - `grey`: opacity of the grey laid over the recruit (0..1); negative: full grey if bought, nothing otherwise;
// - `appear`: end of turn, progress (0..1) of each price coin's return, fading in and growing.
struct RecapCoins {
    std::string god;
    int cell = 0;
    int hidden = 0;
    int pending = 0;
    float grey = -1.f;
    std::vector<float> appear;
};
// Centers of the price coins of recruit `cell` (0: the turn's 1st) in `god`'s helper, and their size.
std::vector<sf::Vector2f> recruit_coin_centers(const GameView& view, sf::FloatRect area, const std::string& god, int cell,
                                               float* size = nullptr);

// `seat`: our player (their reserve shows at the bottom). `hover`: hovered box. `can_bid`: it is
// our turn to bid (impossible boxes are then greyed out). `plus10_god`: god whose "+10" box we
// armed, `plus_tens` times (the next numbered box will give 10 x plus_tens + n).
void draw_track(sf::RenderTarget& target, const GameView& view, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover,
                const std::optional<std::string>& plus10_god = std::nullopt,
                const std::optional<CreatureHit>& creature_hover = std::nullopt,
                std::optional<int> income = std::nullopt,  // expected income next round, shown right of the gold
                int plus_tens = 1,
                float shuffle = -1.f,   // 0..1: reshuffle animation (discard -> draw pile); < 0: none
                std::optional<int> gold_shown = std::nullopt,  // gold shown if it differs from the state (coins won, in flight)
                const std::vector<RecapCoins>& recap = {});    // helper coins that left with a recruitment

// Center of our reserve's coin (bottom of the track), where won coins land.
sf::Vector2f reserve_coin_center(sf::FloatRect area);

// Arming a god's "+10" box for the `tens`-th time (bids from 10 x tens + 1 to 10 x tens + 10)
// only makes sense if it is our turn to bid, the game's cap (view.rules.bid_cap)
// allows 10 x tens + 1, a bid in that ten beats the current one and we can
// pay it (Priests deducted).
bool plus10_available(const GameView& view, int seat, const std::string& god, int tens = 1);

// Why the engine would refuse bid `amount` from `seat` on `god` (same rules as `place_bid`
// in core/src/engine.cpp: god just lost, bid to beat, affordable offerings, Priests
// deducted); nothing if it is allowed. Apollo (`amount` 0) is always allowed for the bidder.
std::optional<std::string> bid_refusal(const GameView& view, int seat, const std::string& god, int amount);

// What bidding `amount` on `god` would cost: Priests deducted from our total offerings (shared at 2 players
// with our other bid), never less than 1 gold per offering; same as the engine (offerings_cost).
int offering_cost(const GameView& v, int seat, const std::string& god, int amount);

// Bid given by a click on numbered box `n`, with the "+10" box armed `tens` times.
inline int bid_amount(int n, int tens) { return 10 * tens + n; }
// Tens of a bid placed on the track: the pawn goes on box amount - 10 x tens (1..10),
// the "+10 x tens" marker on the "+10" box.
inline int bid_tens(int amount) { return amount > 0 ? (amount - 1) / 10 : 0; }

// Temple discounts left to `player` (docs/rules.md §5, Temple): their Temples and Metropolises,
// minus those already used (this round in 1.0.4: players[].temples_used; this turn before, when acting).
// `owned` receives the number of Temples (Metropolises included).
int temple_discounts_left(const GameView& view, int player, int* owned = nullptr);

// Coins and pawns left in reserve (off the board): used by the display and tested.
struct Reserve { int fleets = 0; int troops = 0; };
Reserve reserve_of(const GameView& view, int player);

}  // namespace iraklia
