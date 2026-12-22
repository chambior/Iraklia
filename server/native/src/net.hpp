// Network layer: accepts the connections and carries messages between them and the hub. One thread: the hub
// handles messages one at a time, as the Python server does.
#pragma once

#include <atomic>
#include <string>

#include "hub.hpp"

namespace iraklia::server {

/// Listens, then serves until `stop`. Throws std::runtime_error if the address cannot be used.
void serve(Hub& hub, const std::string& host, int port, const std::atomic<bool>& stop);

}  // namespace iraklia::server
