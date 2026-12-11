#include "iraklia/types.hpp"

namespace iraklia {

namespace {

constexpr std::array<std::string_view, kGodCount> kGodNames{"apollo", "poseidon", "ares", "zeus",
                                                           "athena"};
constexpr std::array<std::string_view, kCreatureCount> kCreatureNames{
    "siren", "pegasus", "giant",    "chimera", "cyclops", "sphinx", "sylph",  "minotaur", "griffin",
    "medusa", "chiron", "harpy", "polyphemus", "fates",   "satyr",  "dryad", "kraken"};
constexpr std::array<std::string_view, 6> kBuildingNames{"none",       "port",      "fortress",
                                                         "temple",     "university", "metropolis"};
constexpr std::array<std::string_view, 3> kPhaseNames{"offerings", "actions", "finished"};

}  // namespace

std::string_view to_string(God god) noexcept { return kGodNames[static_cast<std::size_t>(god)]; }

std::string_view to_string(Creature creature) noexcept {
    const auto index = static_cast<std::size_t>(creature);
    return index < kCreatureCount ? kCreatureNames[index] : "none";
}

std::string_view to_string(Building building) noexcept {
    return kBuildingNames[static_cast<std::size_t>(building)];
}

std::string_view to_string(Phase phase) noexcept {
    return kPhaseNames[static_cast<std::size_t>(phase)];
}

std::optional<God> god_from_string(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kGodCount; ++i) {
        if (kGodNames[i] == name) return static_cast<God>(i);
    }
    return std::nullopt;
}

std::optional<Creature> creature_from_string(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kCreatureCount; ++i) {
        if (kCreatureNames[i] == name) return static_cast<Creature>(i);
    }
    return std::nullopt;
}

std::string_view to_string(Unit unit) noexcept {
    switch (unit) {
        case Unit::fleet: return "fleet";
        case Unit::troop: return "troop";
        case Unit::priest: return "priest";
        case Unit::philosopher: return "philosopher";
    }
    return "?";
}

std::optional<Building> building_from_string(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kBuildingNames.size(); ++i) {
        if (kBuildingNames[i] == name) return static_cast<Building>(i);
    }
    return std::nullopt;
}

std::optional<Phase> phase_from_string(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kPhaseNames.size(); ++i) {
        if (kPhaseNames[i] == name) return static_cast<Phase>(i);
    }
    return std::nullopt;
}

}  // namespace iraklia
