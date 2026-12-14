#pragma once

// Codes d'erreur du moteur. Une action illégale n'est pas une exception : `apply` renvoie un code
// et laisse l'état intact (chaque gestionnaire valide d'abord, modifie ensuite).

#include <cstdint>
#include <string_view>

namespace iraklia {

enum class ErrorCode : std::uint8_t {
    ok = 0,
    not_implemented,  // action pas encore portée du moteur Python
    too_few_players,
    game_finished,
    not_offerings_phase,
    god_unavailable,
    must_bid_other_god,  // le joueur délogé ne peut pas rester sur le même dieu
    wrong_player,
    apollo_is_free,
    bid_too_small,
    bid_too_large,
    bid_not_raised,
    bid_unaffordable,
    not_actions_phase,
    battle_in_progress,
    bad_apollo_island,         // le premier joueur d'Apollon doit choisir une de ses îles
    unexpected_apollo_island,  // île d'Apollon donnée à qui n'en a pas besoin
    wrong_god,                 // ce dieu ne permet pas cette action
    bad_unit_count,            // pas d'unité, ou plus que le maximum d'un tour
    not_enough_gold,
    fleet_limit,               // 8 flottes au maximum
    troop_limit,               // 8 troupes au maximum
    priest_pool_empty,         // 18 Prêtres en tout
    not_a_sea,
    forbidden_sea,             // Kraken, rivage d'un Polyphème
    not_near_own_island,
    several_attacked_seas,     // on n'attaque qu'une case à la fois en recrutant
    not_your_island,
    foreign_troops,            // l'île porte des troupes adverses
    slot_not_free,
    metropolis_island_needed,  // 4 bâtiments réunis : il faut dire où poser la Métropole
    nothing_to_remove,         // aucune Métropole à créer : rien à retirer
    bad_removal,               // emplacement à retirer invalide, ou types incomplets
    ambiguous_removal,         // plusieurs bâtiments du même type : dire lesquels retirer
    metropolis_island_taken,   // l'île a déjà une Métropole alors qu'une autre île est libre
    wrong_metropolis_count,    // autant d'îles que de Métropoles à créer
    bad_step_count,            // un déplacement fait 1 à 3 cases
    no_fleet_here,             // aucune flotte du joueur à l'origine
    not_enough_units,          // plus d'unités demandées qu'il n'y en a (ou aucune)
    not_adjacent,              // le pas ne mène pas à une case voisine
    group_empty,               // plus aucune flotte à déplacer
    enemy_in_the_way,          // on s'arrête devant une flotte adverse
    nothing_to_pick_up,        // pas assez de flottes amies à ramasser
    bad_drop,                  // on ne laisse que des flottes du groupe
    same_island,               // l'île de départ et d'arrivée sont identiques
    no_troops_here,            // aucune troupe du joueur sur l'île de départ
    unknown_island,
    no_fleet_chain,            // aucune chaîne de flottes amies ne mène à cette île
    last_island,               // on n'attaque pas la dernière île d'un joueur
    no_battle,                 // aucun combat en cours
    not_deciding,              // ce n'est pas à ce joueur de décider
    bad_retreat,               // retraite impossible vers ce lieu
    bad_track_slot,            // case de piste inconnue
    empty_track_slot,          // aucune créature sur cette case
    effect_mismatch,           // les paramètres fournis ne sont pas ceux de la créature
    no_enemy_fleet,            // aucune flotte adverse à cet endroit
    fleet_not_isolated,        // la flotte visée n'est pas isolée
    reserve_not_empty,         // rien à prendre ailleurs tant qu'il reste des flottes en réserve
    fleet_to_take_needed,      // réserve vide : indiquer une flotte à reprendre
    bad_slot,                  // emplacement invalide
    no_building,               // aucun bâtiment à cet emplacement
    metropolis_untouchable,    // le Géant ne détruit pas une Métropole
    bad_replacement,           // bâtiment de remplacement invalide
    nothing_sold,              // le Sphinx doit racheter au moins un pion
    not_enough_priests,
    not_enough_philosophers,
    no_such_fleet,             // pas de flotte du joueur à cet endroit
    no_such_troop,             // pas de troupe du joueur sur cette île
    no_enemy_troop,            // aucune troupe adverse sur cette île
    bad_target,                // cible invalide
    target_has_no_philosopher,
    target_has_no_priest,
    unexpected_metropolis,     // pas de Métropole à créer
    not_in_discard,            // la Chimère ne copie qu'une carte de la défausse
    sylph_battle_not_last,     // un combat clôt les déplacements de Sylphe
    protected_island,          // Chiron protège cette île
    medusa_blocks,             // la Méduse immobilise les troupes de cette île
    bad_figurine,              // créature à figurine inattendue
    bad_pushes,                // il faut repousser chaque case occupée, une seule fois
    bad_push_destination,      // ce n'est pas une destination valable
    push_possible,             // un déplacement est possible : la flotte ne peut pas être détruite
    pushes_without_figurine,   // les deux figurines s'annulent : rien à repousser
    not_adjacent_path,         // le Kraken avance de case voisine en case voisine
    metropolis_pending,        // une conquête a réuni les 4 types : fonder la Métropole d'abord
    no_metropolis_pending,     // aucune Métropole à fonder après une conquête
    philosopher_pool_empty,    // 17 Philosophes en tout
    pickup_disabled,           // variante sans ramassage de navires
    out_of_reach,              // Zéphyr en un seul déplacement : arrivée à plus de 10 cases
    effect_required,           // l'effet de cette créature est possible : il est obligatoire
    clear_track_pending,       // dernière île prise : acheter d'abord les créatures restantes de la piste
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

}  // namespace iraklia
