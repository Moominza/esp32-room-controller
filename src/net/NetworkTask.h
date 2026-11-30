#pragma once

#include "system/SharedState.h"

namespace room
{
constexpr uint32_t kNetworkStackBytes = 12288;

// Runs Wi-Fi and the web server on core 0, away from the sensing loop on
// core 1 (the Barista Controller's task split).
bool startNetworkTask(SharedState& shared);
}  // namespace room
