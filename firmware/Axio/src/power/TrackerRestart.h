#pragma once
#include <atomic>
#include <stdint.h>

namespace axio {

class TrackerRestart {
  static constexpr uint32_t Used = 0x41585231;
  uint32_t &retained;

 public:
  explicit TrackerRestart(uint32_t &rtcMarker) : retained(rtcMarker) {}

  void begin(bool keep) {
    if (!keep) retained = 0;
  }

  bool used() const { return retained == Used; }

  bool claim() {
    if (used()) return false;
    retained = Used;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    return true;
  }
};

}
