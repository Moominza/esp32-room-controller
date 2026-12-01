#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Simulation-only policy core. No network, Arduino, panel or output access.
namespace zone_gateway {
enum class State { Unavailable, Clear, Occupied };
struct Sensor {
  bool seen = false;
  State state = State::Unavailable;
  uint32_t sampledAt = 0;
  void sample(State value, uint32_t now) {
    seen = true; state = value; sampledAt = now;
  }
  State current(uint32_t now, uint32_t timeout) {
    if (!seen || timeout == 0 || uint32_t(now - sampledAt) >= timeout) {
      seen = false; // An expired sample cannot reappear after timer wrap.
      return State::Unavailable;
    }
    return state;
  }
};
struct Config {
  uint32_t members = 0;
  uint32_t timeoutMs = 5000;
  uint32_t detectionMs = 0;
  uint32_t holdMs = 0;
};
struct SimulatedOutput {
  State state = State::Unavailable;
  uint32_t transitions = 0;
  void set(State next) {
    if (next != state) { state = next; ++transitions; }
  }
};
template <std::size_t N> class Zone {
  static_assert(N > 0 && N <= 32, "membership uses a 32-bit mask");
  Config config_;
  State state_ = State::Unavailable;
  bool detecting_ = false, holding_ = false;
  uint32_t detectionStart_ = 0, holdStart_ = 0;
public:
  explicit Zone(Config config) : config_(config) {}
  State evaluate(std::array<Sensor, N>& sensors, uint32_t now) {
    bool valid = config_.members != 0 && config_.timeoutMs > 0
        && config_.timeoutMs < 0x80000000u
        && config_.detectionMs < 0x80000000u
        && config_.holdMs < 0x80000000u;
    bool occupied = false;
    for (std::size_t i = 0; i < 32; ++i) {
      if (!(config_.members & (uint32_t(1) << i))) continue;
      if (i >= N) { valid = false; continue; }
      const State reading = sensors[i].current(now, config_.timeoutMs);
      if (reading == State::Unavailable) valid = false;
      if (reading == State::Occupied) occupied = true;
    }
    // Faults override all delay/hold timers, even while occupancy is held.
    if (!valid) {
      state_ = State::Unavailable; detecting_ = holding_ = false;
      return state_;
    }
    if (occupied) {
      holding_ = false;
      if (state_ == State::Occupied) return state_;
      if (!detecting_) { detecting_ = true; detectionStart_ = now; }
      // A pending detection after recovery must not assert healthy clear.
      if (uint32_t(now - detectionStart_) >= config_.detectionMs)
        state_ = State::Occupied;
      return state_;
    }
    detecting_ = false;
    if (state_ == State::Occupied) {
      if (!holding_) { holding_ = true; holdStart_ = now; }
      if (uint32_t(now - holdStart_) < config_.holdMs) return state_;
    }
    holding_ = false; state_ = State::Clear;
    return state_;
  }
};
} // namespace zone_gateway
