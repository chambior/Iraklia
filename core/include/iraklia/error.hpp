#pragma once

// Engine error codes. An illegal action is not an exception: `apply` returns a code and leaves
// the state untouched (each handler validates first, modifies afterwards).

#include <cstdint>
#include <string_view>

namespace iraklia {

enum class ErrorCode : std::uint8_t {
    ok = 0,
    not_implemented,  // action not yet ported from the Python engine
    too_few_players,
    game_finished,
    not_offerings_phase,
    god_unavailable,
    must_bid_other_god,  // the displaced player cannot stay on the same god
    wrong_player,
    apollo_is_free,
    bid_too_small,
    bid_too_large,
    bid_not_raised,
    bid_unaffordable,
    not_actions_phase,
    battle_in_progress,
    bad_apollo_island,         // Apollo's first player must choose one of their islands
    unexpected_apollo_island,  // Apollo island given by a player who needs none
    wrong_god,                 // this god does not allow this action
    bad_unit_count,            // no unit, or more than a turn's maximum
    not_enough_gold,
    fleet_limit,               // 8 fleets at most
    troop_limit,               // 8 troops at most
    priest_pool_empty,         // 18 Priests in all
    not_a_sea,
    forbidden_sea,             // Kraken, a Polyphemus's shore
    not_near_own_island,
    several_attacked_seas,     // only one hex can be attacked at a time when recruiting
    not_your_island,
    foreign_troops,            // the island holds enemy troops
    slot_not_free,
    metropolis_island_needed,  // 4 buildings gathered: must say where to place the Metropolis
    nothing_to_remove,         // no Metropolis to create: nothing to remove
    bad_removal,               // invalid slot to remove, or incomplete types
    ambiguous_removal,         // several buildings of the same type: must say which to remove
    metropolis_island_taken,   // the island already has a Metropolis while another island is free
    wrong_metropolis_count,    // as many islands as Metropolises to create
    bad_step_count,            // a move covers 1 to 3 hexes
    no_fleet_here,             // no fleet of the player at the origin
    not_enough_units,          // more units requested than there are (or none)
    not_adjacent,              // the step does not lead to a neighbouring hex
    group_empty,               // no fleet left to move
    enemy_in_the_way,          // moves stop in front of an enemy fleet
    nothing_to_pick_up,        // not enough friendly fleets to pick up
    bad_drop,                  // only fleets of the group can be dropped
    same_island,               // origin and destination islands are the same
    no_troops_here,            // no troop of the player on the origin island
    unknown_island,
    no_fleet_chain,            // no chain of friendly fleets leads to this island
    last_island,               // a player's last island cannot be attacked
    no_battle,                 // no battle in progress
    not_deciding,              // it is not this player's decision
    bad_retreat,               // retreat impossible to this place
    bad_track_slot,            // unknown track slot
    empty_track_slot,          // no creature in this slot
    effect_mismatch,           // the parameters given are not the creature's
    no_enemy_fleet,            // no enemy fleet at this place
    fleet_not_isolated,        // the targeted fleet is not isolated
    reserve_not_empty,         // nothing to take elsewhere while fleets remain in reserve
    fleet_to_take_needed,      // empty reserve: must name a fleet to take back
    bad_slot,                  // invalid slot
    no_building,               // no building in this slot
    metropolis_untouchable,    // the Giant does not destroy a Metropolis
    bad_replacement,           // invalid replacement building
    nothing_sold,              // the Sphinx must buy back at least one token
    not_enough_priests,
    not_enough_philosophers,
    no_such_fleet,             // no fleet of the player at this place
    no_such_troop,             // no troop of the player on this island
    no_enemy_troop,            // no enemy troop on this island
    bad_target,                // invalid target
    target_has_no_philosopher,
    target_has_no_priest,
    unexpected_metropolis,     // no Metropolis to create
    not_in_discard,            // the Chimera only copies a card from the discard pile
    sylph_battle_not_last,     // a battle ends the Sylph's moves
    protected_island,          // Chiron protects this island
    medusa_blocks,             // Medusa immobilises the troops of this island
    bad_figurine,              // unexpected figurine creature
    bad_pushes,                // each occupied hex must be pushed, exactly once
    bad_push_destination,      // not a valid destination
    push_possible,             // a move is possible: the fleet cannot be destroyed
    pushes_without_figurine,   // the two figurines cancel out: nothing to push
    not_adjacent_path,         // the Kraken moves from neighbouring hex to neighbouring hex
    metropolis_pending,        // a conquest gathered the 4 types: found the Metropolis first
    no_metropolis_pending,     // no Metropolis to found after a conquest
    philosopher_pool_empty,    // 17 Philosophers in all
    pickup_disabled,           // variant without ship pick-up
    out_of_reach,              // single-move Zephyr: destination more than 10 hexes away
    effect_required,           // this creature's effect is possible: it is mandatory
    clear_track_pending,       // last island taken: first buy the remaining creatures on the track
};

[[nodiscard]] constexpr std::string_view message(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::ok: return "ok";
        case ErrorCode::not_implemented: return "action pas encore implémentée";
        case ErrorCode::too_few_players: return "il faut au moins 2 joueurs";
        case ErrorCode::game_finished: return "la partie est terminée";
        case ErrorCode::not_offerings_phase: return "ce n'est pas la phase d'offrandes";
        case ErrorCode::god_unavailable: return "dieu indisponible ce cycle";
        case ErrorCode::must_bid_other_god: return "le joueur délogé doit miser sur un autre dieu";
        case ErrorCode::wrong_player: return "ce n'est pas à ce joueur de jouer";
        case ErrorCode::apollo_is_free: return "Apollon ne demande aucune offrande";
        case ErrorCode::bid_too_small: return "une offrande vaut au moins 1";
        case ErrorCode::bid_too_large: return "offrande au-delà du plafond de cette partie";
        case ErrorCode::bid_not_raised: return "il faut surenchérir sur l'offrande en cours";
        case ErrorCode::bid_unaffordable: return "offrandes supérieures à ce que le joueur peut payer";
        case ErrorCode::not_actions_phase: return "ce n'est pas la phase d'actions";
        case ErrorCode::battle_in_progress: return "un combat est en cours";
        case ErrorCode::bad_apollo_island: return "le premier joueur d'Apollon doit choisir l'une de ses îles";
        case ErrorCode::unexpected_apollo_island: return "pas de marqueur de prospérité pour ce joueur";
        case ErrorCode::wrong_god: return "ce dieu ne permet pas cette action";
        case ErrorCode::bad_unit_count: return "nombre d'unités invalide pour ce tour";
        case ErrorCode::not_enough_gold: return "pas assez de PO";
        case ErrorCode::fleet_limit: return "8 flottes au maximum";
        case ErrorCode::troop_limit: return "8 troupes au maximum";
        case ErrorCode::priest_pool_empty: return "plus de Prêtres";
        case ErrorCode::not_a_sea: return "ce n'est pas une case de mer";
        case ErrorCode::forbidden_sea: return "aucune flotte ne peut accoster sur cette case";
        case ErrorCode::not_near_own_island: return "la case n'est pas voisine d'une île du joueur";
        case ErrorCode::several_attacked_seas: return "on n'attaque qu'une case à la fois en recrutant";
        case ErrorCode::not_your_island: return "cette île n'est pas au joueur";
        case ErrorCode::foreign_troops: return "l'île porte des troupes adverses";
        case ErrorCode::slot_not_free: return "cet emplacement n'est pas libre";
        case ErrorCode::metropolis_island_needed: return "4 bâtiments réunis : indiquer l'île Métropole";
        case ErrorCode::nothing_to_remove: return "aucune Métropole à créer : rien à retirer";
        case ErrorCode::bad_removal: return "bâtiments à retirer invalides";
        case ErrorCode::ambiguous_removal: return "plusieurs bâtiments d'un même type : indiquer lesquels retirer";
        case ErrorCode::metropolis_island_taken: return "il faut choisir une île sans Métropole";
        case ErrorCode::wrong_metropolis_count: return "mauvais nombre de Métropoles à placer";
        case ErrorCode::bad_step_count: return "un déplacement fait 1 à 3 cases";
        case ErrorCode::no_fleet_here: return "aucune flotte du joueur à l'origine";
        case ErrorCode::not_enough_units: return "pas assez d'unités à l'origine";
        case ErrorCode::not_adjacent: return "la case n'est pas voisine de la précédente";
        case ErrorCode::group_empty: return "plus aucune flotte à déplacer";
        case ErrorCode::enemy_in_the_way: return "un déplacement s'arrête devant une flotte adverse";
        case ErrorCode::nothing_to_pick_up: return "pas assez de flottes amies à ramasser";
        case ErrorCode::bad_drop: return "on ne laisse que des flottes du groupe, et pas au combat";
        case ErrorCode::same_island: return "l'île de départ et d'arrivée sont identiques";
        case ErrorCode::no_troops_here: return "aucune troupe du joueur sur l'île de départ";
        case ErrorCode::unknown_island: return "île inconnue";
        case ErrorCode::no_fleet_chain: return "aucune chaîne de flottes amies ne mène à cette île";
        case ErrorCode::last_island: return "on n'attaque pas la dernière île d'un joueur";
        case ErrorCode::no_battle: return "aucun combat en cours";
        case ErrorCode::not_deciding: return "ce n'est pas à ce joueur de décider";
        case ErrorCode::bad_retreat: return "retraite impossible vers ce lieu";
        case ErrorCode::bad_track_slot: return "case de piste inconnue";
        case ErrorCode::empty_track_slot: return "aucune créature sur cette case";
        case ErrorCode::effect_mismatch: return "les paramètres ne sont pas ceux de cette créature";
        case ErrorCode::no_enemy_fleet: return "aucune flotte adverse à cet endroit";
        case ErrorCode::fleet_not_isolated: return "la flotte visée n'est pas isolée";
        case ErrorCode::reserve_not_empty: return "la réserve n'est pas vide : rien à prendre ailleurs";
        case ErrorCode::fleet_to_take_needed: return "indiquer une flotte à reprendre";
        case ErrorCode::bad_slot: return "emplacement invalide";
        case ErrorCode::no_building: return "aucun bâtiment à cet emplacement";
        case ErrorCode::metropolis_untouchable: return "le Géant ne détruit pas une Métropole";
        case ErrorCode::bad_replacement: return "bâtiment de remplacement invalide";
        case ErrorCode::nothing_sold: return "le Sphinx doit racheter au moins un pion";
        case ErrorCode::not_enough_priests: return "pas assez de Prêtres";
        case ErrorCode::not_enough_philosophers: return "pas assez de Philosophes";
        case ErrorCode::no_such_fleet: return "pas de flotte du joueur à cet endroit";
        case ErrorCode::no_such_troop: return "pas de troupe du joueur sur cette île";
        case ErrorCode::no_enemy_troop: return "aucune troupe adverse sur cette île";
        case ErrorCode::bad_target: return "cible invalide";
        case ErrorCode::target_has_no_philosopher: return "cette cible n'a pas de Philosophe";
        case ErrorCode::target_has_no_priest: return "cette cible n'a pas de Prêtre";
        case ErrorCode::unexpected_metropolis: return "pas de Métropole à créer";
        case ErrorCode::not_in_discard: return "cette créature n'est pas dans la défausse";
        case ErrorCode::sylph_battle_not_last: return "un combat clôt le déplacement";
        case ErrorCode::protected_island: return "Chiron protège cette île";
        case ErrorCode::medusa_blocks: return "Méduse immobilise les troupes de cette île";
        case ErrorCode::bad_figurine: return "créature à figurine inattendue";
        case ErrorCode::bad_pushes: return "il faut repousser chaque case occupée, une seule fois";
        case ErrorCode::bad_push_destination: return "destination de repoussement invalide";
        case ErrorCode::push_possible: return "un déplacement est possible : la flotte ne peut pas être détruite";
        case ErrorCode::pushes_without_figurine: return "les deux figurines s'annulent : rien à repousser";
        case ErrorCode::not_adjacent_path: return "le Kraken avance de case voisine en case voisine";
        case ErrorCode::metropolis_pending:
            return "les 4 types de bâtiments sont réunis : il faut d'abord fonder la Métropole";
        case ErrorCode::no_metropolis_pending: return "aucune Métropole à fonder";
        case ErrorCode::philosopher_pool_empty: return "plus de Philosophes";
        case ErrorCode::pickup_disabled: return "pas de ramassage de navires dans cette partie";
        case ErrorCode::out_of_reach: return "case hors de portée";
        case ErrorCode::effect_required: return "l'effet de cette créature est possible : il est obligatoire";
        case ErrorCode::clear_track_pending:
            return "dernière île prise : il faut d'abord acheter toutes les créatures restantes de la piste";
    }
    return "erreur inconnue";
}

/// Stable name of a code (the enumerator's name, e.g. "bid_too_small"): the protocol sends it as
/// `engine.<name>` so clients can translate `message()` (docs/protocol.md).
[[nodiscard]] constexpr std::string_view code_name(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::ok: return "ok";
        case ErrorCode::not_implemented: return "not_implemented";
        case ErrorCode::too_few_players: return "too_few_players";
        case ErrorCode::game_finished: return "game_finished";
        case ErrorCode::not_offerings_phase: return "not_offerings_phase";
        case ErrorCode::god_unavailable: return "god_unavailable";
        case ErrorCode::must_bid_other_god: return "must_bid_other_god";
        case ErrorCode::wrong_player: return "wrong_player";
        case ErrorCode::apollo_is_free: return "apollo_is_free";
        case ErrorCode::bid_too_small: return "bid_too_small";
        case ErrorCode::bid_too_large: return "bid_too_large";
        case ErrorCode::bid_not_raised: return "bid_not_raised";
        case ErrorCode::bid_unaffordable: return "bid_unaffordable";
        case ErrorCode::not_actions_phase: return "not_actions_phase";
        case ErrorCode::battle_in_progress: return "battle_in_progress";
        case ErrorCode::bad_apollo_island: return "bad_apollo_island";
        case ErrorCode::unexpected_apollo_island: return "unexpected_apollo_island";
        case ErrorCode::wrong_god: return "wrong_god";
        case ErrorCode::bad_unit_count: return "bad_unit_count";
        case ErrorCode::not_enough_gold: return "not_enough_gold";
        case ErrorCode::fleet_limit: return "fleet_limit";
        case ErrorCode::troop_limit: return "troop_limit";
        case ErrorCode::priest_pool_empty: return "priest_pool_empty";
        case ErrorCode::not_a_sea: return "not_a_sea";
        case ErrorCode::forbidden_sea: return "forbidden_sea";
        case ErrorCode::not_near_own_island: return "not_near_own_island";
        case ErrorCode::several_attacked_seas: return "several_attacked_seas";
        case ErrorCode::not_your_island: return "not_your_island";
        case ErrorCode::foreign_troops: return "foreign_troops";
        case ErrorCode::slot_not_free: return "slot_not_free";
        case ErrorCode::metropolis_island_needed: return "metropolis_island_needed";
        case ErrorCode::nothing_to_remove: return "nothing_to_remove";
        case ErrorCode::bad_removal: return "bad_removal";
        case ErrorCode::ambiguous_removal: return "ambiguous_removal";
        case ErrorCode::metropolis_island_taken: return "metropolis_island_taken";
        case ErrorCode::wrong_metropolis_count: return "wrong_metropolis_count";
        case ErrorCode::bad_step_count: return "bad_step_count";
        case ErrorCode::no_fleet_here: return "no_fleet_here";
        case ErrorCode::not_enough_units: return "not_enough_units";
        case ErrorCode::not_adjacent: return "not_adjacent";
        case ErrorCode::group_empty: return "group_empty";
        case ErrorCode::enemy_in_the_way: return "enemy_in_the_way";
        case ErrorCode::nothing_to_pick_up: return "nothing_to_pick_up";
        case ErrorCode::bad_drop: return "bad_drop";
        case ErrorCode::same_island: return "same_island";
        case ErrorCode::no_troops_here: return "no_troops_here";
        case ErrorCode::unknown_island: return "unknown_island";
        case ErrorCode::no_fleet_chain: return "no_fleet_chain";
        case ErrorCode::last_island: return "last_island";
        case ErrorCode::no_battle: return "no_battle";
        case ErrorCode::not_deciding: return "not_deciding";
        case ErrorCode::bad_retreat: return "bad_retreat";
        case ErrorCode::bad_track_slot: return "bad_track_slot";
        case ErrorCode::empty_track_slot: return "empty_track_slot";
        case ErrorCode::effect_mismatch: return "effect_mismatch";
        case ErrorCode::no_enemy_fleet: return "no_enemy_fleet";
        case ErrorCode::fleet_not_isolated: return "fleet_not_isolated";
        case ErrorCode::reserve_not_empty: return "reserve_not_empty";
        case ErrorCode::fleet_to_take_needed: return "fleet_to_take_needed";
        case ErrorCode::bad_slot: return "bad_slot";
        case ErrorCode::no_building: return "no_building";
        case ErrorCode::metropolis_untouchable: return "metropolis_untouchable";
        case ErrorCode::bad_replacement: return "bad_replacement";
        case ErrorCode::nothing_sold: return "nothing_sold";
        case ErrorCode::not_enough_priests: return "not_enough_priests";
        case ErrorCode::not_enough_philosophers: return "not_enough_philosophers";
        case ErrorCode::no_such_fleet: return "no_such_fleet";
        case ErrorCode::no_such_troop: return "no_such_troop";
        case ErrorCode::no_enemy_troop: return "no_enemy_troop";
        case ErrorCode::bad_target: return "bad_target";
        case ErrorCode::target_has_no_philosopher: return "target_has_no_philosopher";
        case ErrorCode::target_has_no_priest: return "target_has_no_priest";
        case ErrorCode::unexpected_metropolis: return "unexpected_metropolis";
        case ErrorCode::not_in_discard: return "not_in_discard";
        case ErrorCode::sylph_battle_not_last: return "sylph_battle_not_last";
        case ErrorCode::protected_island: return "protected_island";
        case ErrorCode::medusa_blocks: return "medusa_blocks";
        case ErrorCode::bad_figurine: return "bad_figurine";
        case ErrorCode::bad_pushes: return "bad_pushes";
        case ErrorCode::bad_push_destination: return "bad_push_destination";
        case ErrorCode::push_possible: return "push_possible";
        case ErrorCode::pushes_without_figurine: return "pushes_without_figurine";
        case ErrorCode::not_adjacent_path: return "not_adjacent_path";
        case ErrorCode::metropolis_pending: return "metropolis_pending";
        case ErrorCode::no_metropolis_pending: return "no_metropolis_pending";
        case ErrorCode::philosopher_pool_empty: return "philosopher_pool_empty";
        case ErrorCode::pickup_disabled: return "pickup_disabled";
        case ErrorCode::out_of_reach: return "out_of_reach";
        case ErrorCode::effect_required: return "effect_required";
        case ErrorCode::clear_track_pending: return "clear_track_pending";
    }
    return "unknown";
}

}  // namespace iraklia
