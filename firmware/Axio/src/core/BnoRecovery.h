#pragma once
#include "BnoPlacement.h"
#include "BnoStatus.h"
#include "../diagnostics/RecoveryTrace.h"

namespace axio {

// Bosch BNO055 page 0 register map.
constexpr uint8_t ChipId = 0x00, PageId = 0x07, ClockStatus = 0x38;
constexpr uint8_t SystemStatus = 0x39, SystemError = 0x3a, Units = 0x3b;
constexpr uint8_t OperationMode = 0x3d, PowerMode = 0x3e, SystemTrigger = 0x3f;
constexpr uint8_t AxisMap = 0x41, AxisSign = 0x42;
constexpr uint8_t ExpectedChipId = 0xa0, ConfigMode = 0, NdofMode = 0x0c;
constexpr uint8_t SystemIdle = 0, FusionRunning = 5, ResetSystem = 0x20, ExternalClock = 0x80;

class BnoRecovery {
  enum class Phase {
    Idle, Bus, Probe, Reset, InternalConfig, InternalSamples,
    ExternalConfig, ExternalSamples, FallbackConfig, FallbackSamples, LateSamples, LateVerify
  };
  enum class Action { Write, Verify, Ensure, Reset };
  enum class OscResume { None, Verified, Startup };
  struct Step {
    Action action;
    uint8_t reg, value, mask;
    uint16_t settleMs;
  };

  static constexpr uint64_t RetryUs = 50000;
  static constexpr uint64_t SampleGapUs = 100000;
  static constexpr unsigned InternalConfirmSamples = 3;
  static constexpr uint64_t VerifyTimeoutUs = 2500000;
  static constexpr uint64_t ResetSettleUs = 650000;  // Bosch AN007
  static constexpr uint16_t EnterConfigMs = 20;     // Bosch table 3-6 specifies 19 ms.
  static constexpr uint16_t EnterNdofMs = 10;       // CONFIGMODE to operation takes 7 ms.
  static constexpr uint16_t CrystalSettleMs = 600;  // Bosch datasheet section 5.5.1.

  RecoveryTrace &trace;
  const bool autoResumeOsc;
  Phase phase = Phase::Idle;
  OscResume oscResume = OscResume::None;
  RecoveryTrace::PhaseResult stats{};
  uint64_t phaseStarted = 0, phaseDeadline = 0, stepDeadline = 0, nextAction = 0;
  uint64_t snapshotDeadline = 0;
  uint64_t firstBadAt = 0, continuousSince = 0, lastValidAt = 0;
  Acquisition firstBad = Acquisition::Valid;
  unsigned consecutive = 0, step = 0, snapshot = 0, resetCommands = 0;
  unsigned consecutiveValid = 0;
  int phaseResult = 0;
  I2cRestart lastBusError = I2cRestart::Ok;
  bool closing = false, pageZero = false, busOpen = true, internalRetried = false;
  bool writeNeeded = false;
  bool oscBlocked = false, exhausted = false, startupZeroReported = false;
  bool lateRetryUsed = false;
  bool resetAcknowledged = false;

  static constexpr Step write(uint8_t reg, uint8_t value, uint16_t settle = 0) {
    return {Action::Write, reg, value, 0xff, settle};
  }
  static constexpr Step verify(uint8_t reg, uint8_t value, uint8_t mask = 0xff) {
    return {Action::Verify, reg, value, mask, 0};
  }
  static constexpr Step ensure(uint8_t reg, uint8_t value, uint8_t mask, uint16_t settle = 0) {
    return {Action::Ensure, reg, value, mask, settle};
  }

  static bool watching(Phase state) {
    return state == Phase::InternalSamples || state == Phase::ExternalSamples ||
           state == Phase::FallbackSamples || state == Phase::LateSamples;
  }

  static const char *event(Phase state) {
    switch (state) {
      case Phase::Bus: return "bno_phase_i2c";
      case Phase::Probe: return "bno_phase_probe";
      case Phase::Reset: return "bno_phase_reset";
      case Phase::InternalConfig: return "bno_phase_internal_config";
      case Phase::InternalSamples: return "bno_phase_internal_samples";
      case Phase::ExternalConfig: return "bno_phase_external_config";
      case Phase::ExternalSamples: return "bno_phase_external_samples";
      case Phase::FallbackConfig: return "bno_phase_fallback_config";
      case Phase::FallbackSamples: return "bno_phase_fallback_samples";
      case Phase::LateSamples: return "bno_phase_late_samples";
      case Phase::LateVerify: return "bno_phase_late_verify";
      case Phase::Idle: return "idle";
    }
    return "unknown";
  }

  void start(Phase state, uint64_t now, uint64_t duration) {
    phase = state;
    phaseStarted = now;
    phaseDeadline = now + duration;
    nextAction = now;
    stepDeadline = now + VerifyTimeoutUs;
    step = snapshot = 0;
    closing = false;
    writeNeeded = false;
    stats = {0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1};
    continuousSince = lastValidAt = 0;
    consecutiveValid = 0;
  }

  void complete(uint64_t now) {
    closing = false;
    trace.add(now, event(phase), phaseResult, stats);
    switch (phase) {
      case Phase::Bus:
        start(phaseResult ? Phase::Probe : Phase::LateSamples, now, phaseResult ? 3000000 : 5000000);
        return;
      case Phase::Probe:
        start(phaseResult ? Phase::Reset : Phase::LateSamples, now, phaseResult ? 9000000 : 5000000);
        return;
      case Phase::Reset:
        if (phaseResult) {
          if (resetAcknowledged) trace.sensorRestarted();
          start(Phase::InternalConfig, now, 9000000);
          return;
        }
        break;
      case Phase::InternalConfig:
        if (phaseResult) {
          start(Phase::InternalSamples, now, 6000000);
          return;
        }
        break;
      case Phase::InternalSamples:
        if (phaseResult) {
          start(Phase::ExternalConfig, now, 9000000);
          return;
        }
        break;
      case Phase::ExternalConfig:
        start(phaseResult ? Phase::ExternalSamples : Phase::FallbackConfig, now, phaseResult ? 5000000 : 9000000);
        return;
      case Phase::ExternalSamples:
        if (!phaseResult) {
          start(Phase::FallbackConfig, now, 9000000);
          return;
        }
        break;
      case Phase::FallbackConfig:
        if (phaseResult) {
          start(Phase::FallbackSamples, now, 5000000);
          return;
        }
        break;
      case Phase::FallbackSamples:
        break;
      case Phase::LateSamples:
        if (phaseResult) {
          start(Phase::LateVerify, now, 4000000);
          return;
        }
        break;
      case Phase::LateVerify:
      case Phase::Idle:
        break;
    }

    if (!phaseResult && !internalRetried &&
        (phase == Phase::InternalConfig || phase == Phase::InternalSamples)) {
      internalRetried = true;
      start(Phase::InternalConfig, now, 9000000);
    } else if (!phaseResult && phase != Phase::LateSamples && phase != Phase::LateVerify) {
      start(Phase::LateSamples, now, 5000000);
    } else {
      exhausted = !phaseResult;
      if (phaseResult) {
        ++recovered;
        if (autoResumeOsc) oscResume = OscResume::Verified;
      }
      phase = Phase::Idle;
      consecutive = 0;
      consecutiveValid = 0;
    }
  }

  void finish(uint64_t now, bool passed) {
    phaseResult = passed ? 1 : 0;
    stats.elapsedUs = uint32_t(now - phaseStarted);
    if (busOpen && pageZero) {
      closing = true;
      nextAction = now;
      snapshotDeadline = now + VerifyTimeoutUs;
    } else {
      complete(now);
    }
  }

  template<class Device> int read(Device &device, uint8_t reg) {
    uint8_t value = 0;
    if (!device.powerRead(reg, value)) {
      ++stats.i2cErrors;
      return -1;
    }
    return value;
  }

  int verifyObservation() const {
    if (stats.operationMode < 0 || (stats.operationMode & 0x0f) != NdofMode) return OperationMode;
    if (stats.systemStatus != FusionRunning) return SystemStatus;
    if (stats.clockStatus < 0 || (stats.clockStatus & 1)) return ClockStatus;
    const uint8_t expected = phase == Phase::ExternalSamples ? ExternalClock : 0;
    if (stats.clockSelect < 0 || (stats.clockSelect & ExternalClock) != expected) return SystemTrigger;
    return -1;
  }

  template<class Device, class Clock> void snapshotTick(Device &device, const Clock &clock) {
    static constexpr uint8_t registers[] = {OperationMode, SystemStatus, SystemError, SystemTrigger, ClockStatus};
    int16_t *const values[] = {&stats.operationMode, &stats.systemStatus, &stats.systemError,
                              &stats.clockSelect, &stats.clockStatus};
    *values[snapshot] = int16_t(read(device, registers[snapshot]));
    if (++snapshot != sizeof(registers)) return;
    const uint64_t now = clock.nowUs();
    if (phaseResult && watching(phase) && phase != Phase::LateSamples) {
      stats.failedRegister = int16_t(verifyObservation());
      stats.elapsedUs = uint32_t(now - phaseStarted);
      if (stats.failedRegister >= 0) {
        if (now < snapshotDeadline) {
          snapshot = 0;
          nextAction = now + RetryUs;
          return;
        }
        phaseResult = 0;
      }
    }
    complete(now);
  }

  static const Step *sequence(Phase state, unsigned &count) {
    static constexpr Step probe[] = {verify(PageId, 0), verify(ChipId, ExpectedChipId)};
    static constexpr Step reset[] = {
      ensure(OperationMode, ConfigMode, 0x0f, EnterConfigMs), verify(OperationMode, ConfigMode, 0x0f),
      verify(SystemStatus, SystemIdle),
      {Action::Reset, SystemTrigger, ResetSystem, 0xff, 0},
      verify(PageId, 0), verify(ChipId, ExpectedChipId), verify(OperationMode, ConfigMode, 0x0f),
      verify(SystemStatus, SystemIdle)
    };
    static constexpr Step internal[] = {
      verify(PageId, 0), verify(ChipId, ExpectedChipId),
      ensure(OperationMode, ConfigMode, 0x0f, EnterConfigMs), verify(OperationMode, ConfigMode, 0x0f),
      write(PowerMode, 0, 10), verify(PowerMode, 0, 0x03),
      // The sensor normally selects its internal oscillator at reset. Check
      // the selection before writing and always verify that the clock is ready.
      ensure(SystemTrigger, 0, ExternalClock),
      verify(ClockStatus, 0, 0x01),
      verify(SystemTrigger, 0, ExternalClock),
      write(Units, 0x80), verify(Units, 0x80),
      write(AxisMap, bnoPlacement.map), verify(AxisMap, bnoPlacement.map),
      write(AxisSign, bnoPlacement.sign), verify(AxisSign, bnoPlacement.sign),
      write(OperationMode, NdofMode, EnterNdofMs), verify(OperationMode, NdofMode, 0x0f),
      verify(SystemStatus, FusionRunning)
    };
    static constexpr Step external[] = {
      write(OperationMode, ConfigMode, EnterConfigMs), verify(OperationMode, ConfigMode, 0x0f),
      write(SystemTrigger, ExternalClock, CrystalSettleMs), verify(ClockStatus, 0, 0x01),
      verify(SystemTrigger, ExternalClock, ExternalClock),
      write(OperationMode, NdofMode, EnterNdofMs), verify(OperationMode, NdofMode, 0x0f),
      verify(SystemStatus, FusionRunning)
    };
    static constexpr Step late[] = {
      verify(PageId, 0), verify(ChipId, ExpectedChipId), verify(ClockStatus, 0, 0x01),
      verify(PowerMode, 0, 0x03), verify(Units, 0x80),
      verify(AxisMap, bnoPlacement.map), verify(AxisSign, bnoPlacement.sign),
      verify(OperationMode, NdofMode, 0x0f), verify(SystemStatus, FusionRunning)
    };

    switch (state) {
      case Phase::Probe: count = sizeof(probe) / sizeof(*probe); return probe;
      case Phase::Reset: count = sizeof(reset) / sizeof(*reset); return reset;
      case Phase::ExternalConfig: count = sizeof(external) / sizeof(*external); return external;
      case Phase::LateVerify: count = sizeof(late) / sizeof(*late); return late;
      default: count = sizeof(internal) / sizeof(*internal); return internal;
    }
  }

 public:
  static constexpr unsigned ConfirmSamples = 3;
  uint64_t zeroSamples = 0, busFailures = 0, busRestarts = 0, attempts = 0, recovered = 0;

  explicit BnoRecovery(RecoveryTrace &log, bool resumeOsc = false) : trace(log), autoResumeOsc(resumeOsc) {}

  bool blocksAcquisition() const {
    return closing || (phase != Phase::Idle && !watching(phase));
  }

  bool oscLatched() const { return oscBlocked; }
  void retainOscMute() {
    oscBlocked = true;
    if (autoResumeOsc) oscResume = OscResume::Startup;
  }
  bool trackerRestartDue() const { return exhausted; }

  const char *status() const {
    if (phase == Phase::Idle && exhausted) return "awaiting_sensor";
    return event(phase);
  }

  void cancel(uint64_t now) {
    if (phase != Phase::Idle) {
      stats.elapsedUs = uint32_t(now - phaseStarted);
      trace.add(now, event(phase), -2, stats);
    }
    phase = Phase::Idle;
    consecutive = consecutiveValid = 0;
    closing = exhausted = false;
  }

  void sample(uint64_t now, Acquisition result) {
    if (result == Acquisition::ZeroQuaternion) ++zeroSamples;
    if (result == Acquisition::ReadError) ++busFailures;
    if (watching(phase) && !closing) {
      if (result != Acquisition::Valid) {
        continuousSince = 0;
        if (result == Acquisition::ZeroQuaternion) ++stats.zeroSamples;
        else ++stats.i2cErrors;
        return;
      }
      if (++stats.validSamples == 1) {
        const char *name = phase == Phase::InternalSamples ? "bno_internal_first_complete" :
                           phase == Phase::ExternalSamples ? "bno_external_first_complete" :
                           phase == Phase::FallbackSamples ? "bno_fallback_first_complete" :
                           "bno_late_first_complete";
        trace.add(now, name);
      }
      if (!continuousSince || now - lastValidAt > SampleGapUs) {
        continuousSince = now;
        consecutiveValid = 0;
      }
      lastValidAt = now;
      ++consecutiveValid;
      const bool ready = phase == Phase::InternalSamples ? consecutiveValid >= InternalConfirmSamples
                                                        : now - continuousSince >= 1000000;
      if (ready) finish(now, true);
      return;
    }
    if (phase != Phase::Idle) return;
    if (result == Acquisition::Valid) {
      if (autoResumeOsc && oscBlocked && oscResume == OscResume::None) {
        // Confirm late samples if recovery already ended without verification.
        if (!lateRetryUsed) {
          lateRetryUsed = true;
          exhausted = false;
          start(Phase::LateSamples, now, 5000000);
        }
        return;
      }
      if (exhausted || (startupZeroReported && trace.sampleSequence == 1)) {
        trace.add(now, "bno_samples_resumed");
      }
      if (oscResume == OscResume::Verified ||
          (oscResume == OscResume::Startup && ++consecutiveValid >= InternalConfirmSamples)) {
        oscBlocked = false;
        oscResume = OscResume::None;
        trace.add(now, "osc_resume_ready");
      }
      exhausted = false;
      consecutive = 0;
      return;
    }
    if (oscResume == OscResume::Startup) {
      consecutiveValid = 0;
      return;
    }
    if (exhausted) return;
    if (!trace.sampleSequence) {
      if (!startupZeroReported) trace.add(now, "bno_startup_sample_invalid", int32_t(result));
      startupZeroReported = true;
      return;
    }
    if (++consecutive == 1) {
      firstBadAt = now;
      firstBad = result;
    }
    if (consecutive < ConfirmSamples) return;
    trace.add(firstBadAt, "bno_first_bad_sample", int32_t(firstBad));
    trace.add(now, "bno_incident_confirmed");
    if (!oscBlocked) {
      oscBlocked = true;
      trace.add(now, "osc_latched_after_fault");
    }
    pageZero = false;
    internalRetried = false;
    lateRetryUsed = false;
    oscResume = OscResume::None;
    lastBusError = I2cRestart::Ok;
    resetCommands = 0;
    resetAcknowledged = false;
    start(Phase::Bus, now, 1000000);
  }

  // Register polling and settling use scheduler ticks. Acquisition remains on the
  // ordinary path during observation phases to verify a complete published sample.
  template<class Device, class Clock> void tick(Device &device, const Clock &clock) {
    if (phase == Phase::Idle) return;
    if (closing) {
      if (clock.nowUs() >= nextAction) snapshotTick(device, clock);
      return;
    }
    const uint64_t now = clock.nowUs();
    if (now >= phaseDeadline) {
      finish(now, false);
      return;
    }
    if (watching(phase) || now < nextAction) return;
    if (phase == Phase::Bus) {
      const auto outcome = device.restartI2c();
      busOpen = outcome == I2cRestart::Ok;
      if (busOpen) {
        ++busRestarts;
        finish(clock.nowUs(), true);
      } else {
        ++stats.i2cErrors;
        if (outcome != lastBusError) trace.add(clock.nowUs(), "i2c_restart_error", int32_t(outcome));
        lastBusError = outcome;
        nextAction = clock.nowUs() + 250000;
      }
      return;
    }

    unsigned count = 0;
    const Step &current = sequence(phase, count)[step];
    stats.failedRegister = current.reg;
    if (now >= stepDeadline) {
      finish(now, false);
      return;
    }

    bool accepted = false;
    uint64_t settle = uint64_t(current.settleMs) * 1000;
    if (current.action == Action::Reset) {
      if (!resetCommands) ++attempts;
      ++resetCommands;
      const bool acknowledged = device.powerWrite(current.reg, current.value);
      resetAcknowledged = acknowledged;
      if (!acknowledged) ++stats.i2cErrors;
      trace.add(clock.nowUs(), "bno_reset_command", acknowledged ? 1 : 0);
      // A missing ACK does not prove that the reset write was ignored.
      pageZero = false;
      settle = ResetSettleUs;
      accepted = acknowledged || resetCommands >= 2;
    } else if (current.action == Action::Write || (current.action == Action::Ensure && writeNeeded)) {
      accepted = device.powerWrite(current.reg, current.value);
      if (!accepted) ++stats.i2cErrors;
      writeNeeded = false;
    } else {
      const int value = read(device, current.reg);
      stats.failedValue = int16_t(value);
      accepted = value >= 0 && (value & current.mask) == current.value;
      if (current.reg == PageId) pageZero = accepted;
      if (current.action == Action::Ensure) {
        settle = 0;
        if (value >= 0 && !accepted) {
          writeNeeded = true;
          return;
        }
      }
    }

    const uint64_t done = clock.nowUs();
    if (!accepted) {
      nextAction = done + (settle > RetryUs ? settle : RetryUs);
      return;
    }
    stats.failedRegister = -1;
    stats.failedValue = -1;
    if (++step == count) {
      finish(done, true);
      return;
    }
    nextAction = done + settle;
    stepDeadline = nextAction + VerifyTimeoutUs;
  }
};

}
