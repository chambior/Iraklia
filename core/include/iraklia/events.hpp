#pragma once

// Événements : ce que le moteur raconte à ceux qui l'écoutent (client, journal, tests). Même
// représentation que les actions : un type valeur étiqueté, sans allocation.

#include <array>
#include <cstdint>

#include "iraklia/small_vec.hpp"
#include "iraklia/state.hpp"
#include "iraklia/tagged.hpp"
#include "iraklia/types.hpp"

namespace iraklia {

enum class EventKind : std::uint8_t {
    cycle_started,
    income_received,
    bid_placed,
    bid_displaced,
    offerings_paid,
    actions_started,
};

struct CycleStarted {
    static constexpr EventKind kind = EventKind::cycle_started;
    std::uint16_t cycle = 0;
    SmallVec<PlayerId, kMaxPlayers> turn_order{};
    SmallVec<God, 4> gods{};  // dieux visibles, dans l'ordre de la piste
    std::array<Creature, kTrackSlots> creatures{};
};

struct IncomeReceived {
    static constexpr EventKind kind = EventKind::income_received;
    std::uint16_t amount = 0;
    PlayerId player = 0;
    std::uint8_t reserved = 0;
};

struct BidPlaced {
    static constexpr EventKind kind = EventKind::bid_placed;
    PlayerId player = 0;
    God god = God::apollo;
    std::uint8_t amount = 0;
};

struct BidDisplaced {
    static constexpr EventKind kind = EventKind::bid_displaced;
    PlayerId player = 0;  // doit immédiatement miser sur un autre dieu
    God god = God::apollo;
};

struct Payment {
    PlayerId player = 0;
    std::uint8_t cost = 0;  // PO payés
};

struct OfferingsPaid {
    static constexpr EventKind kind = EventKind::offerings_paid;
    SmallVec<Payment, kMaxPlayers> payments{};  // triés par joueur
};

struct ActionsStarted {
    static constexpr EventKind kind = EventKind::actions_started;
    SmallVec<ActionSlot, kMaxPlayers> order{};
};

using Event = Tagged<EventKind, 48, 16>;
static_assert(sizeof(Event) == 48);

}  // namespace iraklia
