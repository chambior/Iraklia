#pragma once

// Où vont les événements. Le moteur est générique sur le « puits » : avec `NullSink` (recherche,
// playouts) la production d'événements disparaît à la compilation ; avec `EventLog` on garde tout.

#include <array>
#include <concepts>
#include <cstddef>
#include <vector>

#include "iraklia/assert.hpp"
#include "iraklia/events.hpp"

namespace iraklia {

template <class S>
concept EventSink = requires(S& sink, const Event& event) { sink.emit(event); };

struct NullSink {
    constexpr void emit(const Event&) const noexcept {}
};

/// Garde les événements d'un coup en attendant de savoir s'il réussit (un effet de créature peut
/// échouer après avoir déjà « produit » des événements) ; `flush` les remet au vrai puits.
template <std::size_t N>
class BufferSink {
public:
    void emit(const Event& event) {
        IRAKLIA_ASSERT(size_ < N);
        events_[size_++] = event;
    }
    template <EventSink S>
    void flush(S& sink) const {
        for (std::size_t i = 0; i < size_; ++i) sink.emit(events_[i]);
    }

private:
    std::array<Event, N> events_{};
    std::size_t size_ = 0;
};

struct EventLog {
    std::vector<Event> events;
    void emit(const Event& event) { events.push_back(event); }
};

static_assert(EventSink<NullSink> && EventSink<EventLog>);

}  // namespace iraklia
