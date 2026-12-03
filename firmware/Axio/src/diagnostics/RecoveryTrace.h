#pragma once
#include <atomic>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace axio {

class RecoveryTrace {
 public:
  static constexpr unsigned Capacity = 64;
  static constexpr unsigned PageSize = 8;
  static constexpr uint64_t HttpFairnessUs = 20000;

  struct PhaseResult {
    uint32_t elapsedUs;
    uint16_t i2cErrors, validSamples, zeroSamples;
    int16_t operationMode, systemStatus, systemError;
    int16_t clockSelect, clockStatus, failedRegister, failedValue;
  };

  struct Event {
    uint64_t atUs;
    uint64_t sampleSequence;
    uint64_t lastHttpTickUs;
    uint32_t id;
    uint32_t bootId;
    int32_t value;
    char name[40];
    PhaseResult phase;
  };

  // Trivial storage for RTC_NOINIT. Keep pointers and runtime counters out of it.
  struct Storage {
    uint32_t layout;
    uint32_t sensorRestarts;
    Event events[Capacity];
  };

 private:
  static constexpr uint32_t PreviousLayout = 0x41585433;
  static constexpr uint32_t Layout = 0x41585434;
  Storage &storage;
  uint32_t firstId = 1, lastId = 0;
  uint64_t lastHttpBudgetUs = 0;
  bool gapReported = false;
  bool tickInSession = false;
  unsigned httpStateEvents = 0, httpGapEvents = 0;

  bool committed(uint32_t id) const {
    const auto &event = at(id);
    return event.id == id && event.bootId && event.bootId <= id &&
           event.name[0] && memchr(event.name, '\0', sizeof(event.name));
  }

 public:
  explicit RecoveryTrace(Storage &buffer) : storage(buffer) {}

  uint32_t bootId = 0;
  unsigned retainedAtBoot = 0;
  uint64_t sampleSequence = 0;
  uint64_t lastHttpTickUs = 0;
  uint64_t httpTicks = 0;
  uint64_t forcedHttpBudgets = 0;
  uint64_t maxHttpGapUs = 0;
  bool httpEligible = false;
  bool httpListening = false;

  uint64_t oldest() const { return firstId; }
  uint64_t newest() const { return lastId; }
  const Event &at(uint64_t id) const { return storage.events[(id - 1) % Capacity]; }
  uint32_t sensorRestarts() const { return storage.sensorRestarts; }
  void sensorRestarted() {
    ++storage.sensorRestarts;
    std::atomic_thread_fence(std::memory_order_seq_cst);
  }

  void begin(uint64_t now, int32_t resetReason, bool retain, bool keepRestartCount = false) {
    if (retain && (storage.layout == Layout || storage.layout == PreviousLayout)) {
      if (!keepRestartCount || storage.layout == PreviousLayout) storage.sensorRestarts = 0;
      for (unsigned index = 0; index < Capacity; ++index) {
        const uint32_t id = storage.events[index].id;
        if (id > lastId && (id - 1) % Capacity == index && committed(id)) lastId = id;
      }
      if (lastId) {
        firstId = lastId;
        while (firstId > 1 && lastId - firstId + 1 < Capacity && committed(firstId - 1)) --firstId;
        retainedAtBoot = lastId - firstId + 1;
      }
    } else {
      memset(&storage, 0, sizeof(storage));
    }
    storage.layout = Layout;
    bootId = lastId + 1;
    add(now, "boot", resetReason);
  }

  void add(uint64_t now, const char *name, int32_t value = -1, const PhaseResult &phase = {}) {
    const uint32_t id = lastId + 1;
    auto &event = storage.events[(id - 1) % Capacity];
    // A reset during a write leaves an uncommitted slot, never half an event.
    event.id = 0;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    event.atUs = now;
    event.sampleSequence = sampleSequence;
    event.lastHttpTickUs = lastHttpTickUs;
    event.bootId = bootId;
    event.value = value;
    event.phase = phase;
    strncpy(event.name, name, sizeof(event.name) - 1);
    event.name[sizeof(event.name) - 1] = '\0';
    std::atomic_thread_fence(std::memory_order_seq_cst);
    event.id = id;
    lastId = id;
    if (lastId - firstId >= Capacity) ++firstId;
  }

  bool allowHttp(uint64_t now, bool normalBudget) {
    if (!normalBudget && now - lastHttpBudgetUs < HttpFairnessUs) return false;
    lastHttpBudgetUs = now;
    if (!normalBudget && httpEligible) ++forcedHttpBudgets;
    return true;
  }

  void observeHttp(uint64_t now, bool eligible, bool listening) {
    if (eligible != httpEligible && httpStateEvents < 8) {
      add(now, eligible ? "http_network_available" : "http_network_lost");
      ++httpStateEvents;
    }
    if (listening != httpListening && httpStateEvents < 8) {
      add(now, listening ? "http_listener_open" : "http_listener_closed");
      ++httpStateEvents;
    }
    if (!listening || !httpListening) {
      gapReported = false;
      tickInSession = false;
    }
    httpEligible = eligible;
    httpListening = listening;
    if (listening && tickInSession && now - lastHttpTickUs >= 100000 && !gapReported && httpGapEvents < 2) {
      add(now, "http_service_gap");
      gapReported = true;
      ++httpGapEvents;
    }
  }

  void httpTick(uint64_t now) {
    if (tickInSession && now - lastHttpTickUs > maxHttpGapUs) maxHttpGapUs = now - lastHttpTickUs;
    tickInSession = true;
    lastHttpTickUs = now;
    ++httpTicks;
    if (gapReported) {
      add(now, "http_service_resumed");
      gapReported = false;
    }
  }
};

}
