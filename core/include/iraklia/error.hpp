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
        case ErrorCode::bid_too_large: return "une offrande vaut au plus 20";
        case ErrorCode::bid_not_raised: return "il faut surenchérir sur l'offrande en cours";
        case ErrorCode::bid_unaffordable: return "offrandes supérieures à ce que le joueur peut payer";
        case ErrorCode::not_actions_phase: return "ce n'est pas la phase d'actions";
        case ErrorCode::battle_in_progress: return "un combat est en cours";
        case ErrorCode::bad_apollo_island: return "le premier joueur d'Apollon doit choisir l'une de ses îles";
        case ErrorCode::unexpected_apollo_island: return "pas de marqueur de prospérité pour ce joueur";
    }
    return "erreur inconnue";
}

}  // namespace iraklia
