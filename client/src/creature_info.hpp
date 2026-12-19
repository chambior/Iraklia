// Names and effects of the 17 creatures (help text; docs/rules.md §6 is authoritative).
#pragma once
#include <string>

#include "i18n.hpp"

namespace iraklia {

struct CreatureInfo {
    const char* id;
    const char* name;
    bool figurine;  // lasting effect with a figurine on the board
    const char* effect;
};

inline constexpr CreatureInfo kCreatures[] = {
    {"siren", "Sirène", false, "Retire une flotte isolée adverse et la remplace par une des nôtres."},
    {"pegasus", "Pégase", false, "Déplace des troupes d'une île à une autre, sans chaîne de flottes."},
    {"giant", "Géant", false, "Détruit un bâtiment (pas une Métropole)."},
    {"chimera", "Chimère", false, "Prend une carte de la défausse et applique son effet, puis remélange."},
    {"cyclops", "Cyclope", false, "Remplace un de nos bâtiments par un autre type."},
    {"sphinx", "Sphinx", false, "Revend flottes, troupes, Prêtres, Philosophes à 2 PO l'unité."},
    {"sylph", "Zéphyr", false, "Déplace nos flottes de 10 cases au total, sans Poséidon."},
    {"minotaur", "Minotaure", true, "Compte comme 2 troupes pour défendre l'île et ne bat jamais en retraite."},
    {"griffin", "Griffon", false, "Vole la moitié des PO d'un joueur, qui montre sa fortune."},
    {"medusa", "Méduse", true, "Les troupes de l'île ne peuvent pas être déplacées."},
    {"chiron", "Chiron", true, "Protège l'île contre Pégase, Géant et Harpie."},
    {"harpy", "Harpie", false, "Retire une troupe du plateau (rendue à son propriétaire)."},
    {"polyphemus", "Polyphème", true, "Repousse les flottes adjacentes à l'île ; aucune flotte ne peut y accoster."},
    {"fates", "Les Grées", false, "Touche de nouveau ses revenus."},
    {"satyr", "Pan", false, "Vole un Philosophe au joueur de son choix."},
    {"dryad", "Dryade", false, "Vole un Prêtre au joueur de son choix."},
    {"kraken", "Kraken", true, "Détruit les flottes d'une case de mer (+1 case par PO de plus) et l'interdit."},
};

inline const CreatureInfo* creature_info(const std::string& id) {
    for (const auto& c : kCreatures) if (id == c.id) return &c;
    return nullptr;
}
// Displayed name and effect, in the game language (the table holds the French).
inline std::string creature_name(const std::string& id) {
    const auto* c = creature_info(id);
    return c ? i18n::tr(c->name) : id;
}
inline const char* creature_effect(const CreatureInfo& c) { return i18n::tr(c.effect); }

}  // namespace iraklia
