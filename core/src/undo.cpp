#include "iraklia/undo.hpp"

namespace iraklia {

namespace {

/// Does the event reveal information (dice, an opponent's gold, a card from the draw pile)?
bool reveals(const Event& event) {
    switch (event.kind()) {
        case EventKind::battle_started:   // any battle rolls the dice right away
        case EventKind::assault_resolved:
        case EventKind::retreat_offered:
        case EventKind::retreated:
        case EventKind::battle_ended:
            return true;
        case EventKind::creature_effect:  // the Griffin shows its target's gold (also when copied by the Chimera)
            return event.get<CreatureEffect>().creature == Creature::griffin;
        case EventKind::track_replaced:   // Zeus turns over the top card of the draw pile
            return event.get<TrackReplaced>().drawn != Creature::none;
        default:
            return false;
    }
}

}  // namespace

UndoStep undo_step(const State& before, PlayerId player, std::span<const Event> events, const State& after) {
    if (before.phase != Phase::actions || before.action_cursor >= before.action_order.size()) {
        return UndoStep::outside;
    }
    if (after.phase != Phase::actions || after.cycle != before.cycle || after.action_cursor != before.action_cursor) {
        return UndoStep::turn_over;
    }
    // Another player decided during this turn (retreat...), or the move falls mid-battle.
    if (player != before.action_order[before.action_cursor].player || before.battle.kind != BattleKind::none) {
        return UndoStep::irreversible;
    }
    for (const Event& event : events) {
        if (reveals(event)) return UndoStep::irreversible;
    }
    return UndoStep::reversible;
}

std::string_view to_string(UndoStep step) noexcept {
    switch (step) {
        case UndoStep::outside: return "outside";
        case UndoStep::reversible: return "reversible";
        case UndoStep::irreversible: return "irreversible";
        case UndoStep::turn_over: return "turn_over";
    }
    return "outside";
}

}  // namespace iraklia
