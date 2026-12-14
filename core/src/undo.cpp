#include "iraklia/undo.hpp"

namespace iraklia {

namespace {

/// L'événement révèle-t-il une information (dés, or d'un adversaire, carte de la pioche) ?
bool reveals(const Event& event) {
    switch (event.kind()) {
        case EventKind::battle_started:   // tout combat lance les dés tout de suite
        case EventKind::assault_resolved:
        case EventKind::retreat_offered:
        case EventKind::retreated:
        case EventKind::battle_ended:
            return true;
        case EventKind::creature_effect:  // le Griffon montre l'or de sa cible (aussi copié par la Chimère)
            return event.get<CreatureEffect>().creature == Creature::griffin;
        case EventKind::track_replaced:   // Zeus retourne la première carte de la pioche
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
    // Un autre joueur a décidé pendant ce tour (retraite...), ou le coup tombe en plein combat.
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
