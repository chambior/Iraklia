#pragma once

// Où vont les événements. Le moteur est générique sur le « puits » : avec `NullSink` (recherche,
// playouts) la production d'événements disparaît à la compilation ; avec `EventLog` on garde tout.

#include <concepts>
#include <vector>

#include "iraklia/events.hpp"

namespace iraklia {

template <class S>
concept EventSink = requires(S& sink, const Event& event) { sink.emit(event); };

struct NullSink {
    constexpr void emit(const Event&) const noexcept {}
};

struct EventLog {
    std::vector<Event> events;
    void emit(const Event& event) { events.push_back(event); }
};

static_assert(EventSink<NullSink> && EventSink<EventLog>);

}  // namespace iraklia
