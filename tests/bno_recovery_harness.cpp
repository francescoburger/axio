#include <cassert>
#include <cstring>
#include <type_traits>
#include "core/BnoRecovery.h"
#include "power/TrackerRestart.h"

using namespace axio;

static_assert(std::is_trivial<RecoveryTrace::Storage>::value, "RTC storage must have no initialization code");

struct Clock {
  uint64_t now = 0;
  uint64_t nowUs() const { return now; }
};

struct Device {
  Clock &clock;
  uint8_t values[256] = {};
  uint64_t resetUntil = 0, ndofAt = 0, crystalAt = 0;
  uint64_t externalWrittenAt = 0, firstExternalModeWrite = 0;
  uint64_t internalWrittenAt = 0, internalReadyAt = 0, fallbackModeWrite = 0;
  uint64_t crystalDelay = 900000, ndofDelay = 110000;
  uint64_t internalDelay = 0;
  unsigned attempts = 0, restarts = 0, resets = 0, internalWrites = 0;
  unsigned failEvery = 0;
  bool crystalWorks = true, busUnavailable = false, firstResetNoAck = false;
  bool externalNdofFails = false;
  bool powerUnavailable = false, pendingNdof = false, pendingCrystal = false;

  explicit Device(Clock &c) : clock(c) { values[ChipId] = ExpectedChipId; }

  I2cRestart restartI2c() {
    ++restarts;
    return busUnavailable ? I2cRestart::BeginFailed : I2cRestart::Ok;
  }

  bool failTransaction() {
    assert(clock.now >= resetUntil);
    ++attempts;
    return failEvery && attempts % failEvery == 0;
  }

  bool powerRead(uint8_t reg, uint8_t &value) {
    if (failTransaction()) return false;
    if (pendingNdof && clock.now >= ndofAt) {
      values[OperationMode] = NdofMode;
      values[SystemStatus] = FusionRunning;
      pendingNdof = false;
    }
    if (pendingCrystal && clock.now >= crystalAt) {
      values[ClockStatus] = 0;
      values[SystemTrigger] = crystalWorks ? ExternalClock : 0;
      pendingCrystal = false;
    }
    if (internalReadyAt && clock.now >= internalReadyAt) {
      values[ClockStatus] = 0;
      values[SystemTrigger] = 0;
      internalReadyAt = 0;
    }
    value = values[reg];
    return true;
  }

  bool powerWrite(uint8_t reg, uint8_t value) {
    if (failTransaction()) return false;
    if (reg == PowerMode && powerUnavailable) return false;
    if (reg == SystemTrigger && value == ResetSystem) {
      ++resets;
      resetUntil = clock.now + 650000;
      values[OperationMode] = 0x10;
      values[SystemStatus] = SystemIdle;
      values[SystemTrigger] = 0;
      return !firstResetNoAck || resets > 1;
    }
    if (reg == SystemTrigger && value == ExternalClock) {
      externalWrittenAt = clock.now;
      crystalAt = clock.now + crystalDelay;
      values[ClockStatus] = 1;
      pendingCrystal = true;
      return true;
    }
    if (reg == OperationMode && value == NdofMode) {
      if (externalWrittenAt && !firstExternalModeWrite) firstExternalModeWrite = clock.now;
      if (internalWrittenAt) fallbackModeWrite = clock.now;
      if (externalNdofFails && values[SystemTrigger] == ExternalClock) return true;
      ndofAt = clock.now + ndofDelay;
      pendingNdof = true;
      return true;
    }
    if (reg == OperationMode && value == ConfigMode) {
      pendingNdof = false;
      values[SystemStatus] = SystemIdle;
    }
    if (reg == SystemTrigger && !value) {
      ++internalWrites;
      internalWrittenAt = clock.now;
      pendingCrystal = false;
      if (internalDelay) {
        internalReadyAt = clock.now + internalDelay;
        values[ClockStatus] = 1;
        return true;
      }
      values[ClockStatus] = 0;
    }
    values[reg] = value;
    return true;
  }
};

struct Fixture {
  RecoveryTrace::Storage storage{};
  RecoveryTrace trace{storage};
  Clock clock;
  Device device{clock};
  BnoRecovery recovery;

  explicit Fixture(bool resumeOsc = false) : recovery(trace, resumeOsc) { trace.begin(0, 1, false); }

  void incident() {
    trace.sampleSequence = 1;
    for (unsigned index = 0; index < BnoRecovery::ConfirmSamples; ++index) {
      clock.now += 10000;
      recovery.sample(clock.now, Acquisition::ReadError);
    }
    assert(recovery.blocksAcquisition() && recovery.oscLatched());
  }

  void tick(Acquisition sample = Acquisition::Valid) {
    clock.now += 10000;
    const auto before = device.attempts;
    const bool blocked = recovery.blocksAcquisition();
    recovery.tick(device, clock);
    assert(device.attempts - before <= 1);
    if (!blocked && !recovery.blocksAcquisition() && !device.busUnavailable) {
      if (sample == Acquisition::Valid) ++trace.sampleSequence;
      recovery.sample(clock.now, sample);
    }
  }

  const RecoveryTrace::Event *find(const char *name) {
    for (uint64_t id = trace.oldest(); id <= trace.newest(); ++id) {
      if (!strcmp(trace.at(id).name, name)) return &trace.at(id);
    }
    return nullptr;
  }

  void until(const char *name, Acquisition sample = Acquisition::Valid) {
    for (unsigned tickCount = 0; tickCount < 6500 && !find(name); ++tickCount) tick(sample);
    assert(find(name));
  }
};

void skipsWritingTheInternalClockWhenItIsAlreadySelected() {
  Fixture f;
  f.device.crystalDelay = 80000;
  f.incident();
  f.until("bno_phase_external_samples");
  assert(f.device.values[AxisMap] == bnoPlacement.map);
  assert(f.device.values[AxisSign] == bnoPlacement.sign);
  assert(f.device.internalWrites == 0);
  assert(f.find("bno_phase_internal_config")->phase.elapsedUs < 600000);
  assert(f.device.firstExternalModeWrite - f.device.externalWrittenAt >= 600000);
}

void waitsOnlyUntilTheInternalClockIsReadyDuringFallback() {
  Fixture f;
  f.device.internalDelay = 130000;
  f.device.externalNdofFails = true;
  f.incident();
  f.until("bno_phase_fallback_samples");
  assert(f.device.internalWrites == 1 && f.device.fallbackModeWrite > f.device.internalWrittenAt);
  const auto elapsed = f.device.fallbackModeWrite - f.device.internalWrittenAt;
  assert(elapsed >= f.device.internalDelay && elapsed < 600000);
  assert(f.find("bno_phase_fallback_samples")->value == 1);
}

void waitsForDelayedClockAndModeDespiteIntermittentI2c() {
  Fixture f;
  f.device.failEvery = 7;
  f.device.firstResetNoAck = true;
  f.incident();
  f.until("bno_phase_external_samples");
  assert(f.device.restarts == 1 && f.device.resets == 2 && f.recovery.attempts == 1);
  assert(f.trace.sensorRestarts() == 1);
  assert(f.find("bno_phase_reset")->phase.i2cErrors > 0);
  assert(f.find("bno_phase_internal_config")->phase.i2cErrors > 0);
  assert(f.find("bno_phase_internal_config")->phase.operationMode == NdofMode);
  const auto &internal = *f.find("bno_phase_internal_samples");
  assert(internal.value == 1 && internal.phase.validSamples == 3);
  assert(internal.phase.elapsedUs < 1000000);
  assert(f.device.externalWrittenAt > internal.atUs);
  assert(f.device.firstExternalModeWrite >= f.device.externalWrittenAt + f.device.crystalDelay);
  const auto &external = *f.find("bno_phase_external_samples");
  assert(external.value == 1 && external.phase.clockSelect == ExternalClock);
  assert(f.recovery.oscLatched() && !f.recovery.trackerRestartDue());
  f.tick();
  assert(f.trace.sampleSequence == external.sampleSequence + 1);
}

void acceptsLateCompleteSamplesAndRequiresContinuity() {
  Fixture f;
  f.incident();
  f.until("bno_phase_internal_config");
  for (unsigned i = 0; i < 180; ++i) f.tick(Acquisition::ZeroQuaternion);
  f.tick();
  f.tick();
  f.tick(Acquisition::ReadError);
  f.tick();
  f.tick();
  assert(!f.find("bno_phase_internal_samples") && !f.recovery.blocksAcquisition());
  f.tick();
  assert(f.recovery.blocksAcquisition());
  f.until("bno_phase_internal_samples");
  const auto &observed = *f.find("bno_phase_internal_samples");
  assert(observed.value == 1);
  assert(observed.phase.zeroSamples > 150 && observed.phase.i2cErrors == 1);
  assert(observed.phase.validSamples == 5);
}

void fallsBackToInternalClockWhenExternalClockTimesOut() {
  Fixture f;
  f.device.crystalWorks = false;
  f.incident();
  f.until("bno_phase_fallback_samples");
  const auto &failed = *f.find("bno_phase_external_config");
  assert(failed.value == 0 && failed.phase.failedRegister == SystemTrigger);
  assert(failed.phase.clockSelect == 0);
  assert(f.find("bno_phase_fallback_samples")->value == 1);
  assert(f.find("bno_phase_fallback_samples")->phase.clockSelect == 0);
  assert(f.recovery.oscLatched() && !f.recovery.trackerRestartDue());
  const auto lastSequence = f.trace.sampleSequence;
  f.tick();
  assert(f.trace.sampleSequence == lastSequence + 1);
}

void detectsALaterSwitchBackToTheInternalClock() {
  Fixture f;
  f.incident();
  f.until("bno_phase_external_config");
  assert(f.find("bno_phase_external_config")->value == 1);
  f.device.values[SystemTrigger] = 0;
  f.until("bno_phase_fallback_samples");
  const auto &external = *f.find("bno_phase_external_samples");
  assert(external.phase.validSamples > 90 && external.value == 0);
  assert(external.phase.failedRegister == SystemTrigger);
  assert(f.find("bno_phase_fallback_samples")->value == 1 && !f.recovery.trackerRestartDue());
}

void keepsLookingForLateSamplesBeforeRestarting() {
  Fixture f;
  f.device.powerUnavailable = true;
  f.incident();
  while (std::strcmp(f.recovery.status(), "bno_phase_late_samples") != 0) {
    assert(f.clock.now < 20000000);
    f.tick(Acquisition::ReadError);
    assert(!f.recovery.trackerRestartDue());
  }
  for (unsigned i = 0; i < 200; ++i) f.tick(Acquisition::ZeroQuaternion);
  f.device.values[OperationMode] = NdofMode;
  f.device.values[SystemStatus] = FusionRunning;
  f.device.values[Units] = 0x80;
  f.device.values[AxisMap] = bnoPlacement.map;
  f.device.values[AxisSign] = bnoPlacement.sign;
  f.until("bno_phase_late_verify");
  assert(f.find("bno_phase_late_samples")->value == 1);
  assert(f.find("bno_phase_late_verify")->value == 1 && !f.recovery.trackerRestartDue());
  const auto lastSequence = f.trace.sampleSequence;
  f.tick();
  assert(f.trace.sampleSequence == lastSequence + 1);

  Fixture failed;
  failed.device.busUnavailable = true;
  failed.incident();
  failed.until("bno_phase_late_samples", Acquisition::ReadError);
  assert(failed.find("bno_phase_i2c")->value == 0 && failed.device.attempts == 0);
  assert(failed.recovery.trackerRestartDue());
  failed.recovery.cancel(failed.clock.now);
  assert(!failed.recovery.trackerRestartDue() && failed.recovery.oscLatched());
}

void startupZerosDoNotStartRecovery() {
  Fixture f;
  for (unsigned i = 0; i < 20; ++i) {
    f.recovery.sample(++f.clock.now, Acquisition::ZeroQuaternion);
  }
  assert(f.trace.newest() == 2 && !f.recovery.oscLatched() && !f.recovery.blocksAcquisition());
  f.tick();
  assert(f.find("bno_samples_resumed"));
}

void oscResumesOnFreshDataAfterVerifiedRecovery() {
  const bool crystalOutcomes[] = {true, false};
  for (const bool crystalWorks : crystalOutcomes) {
    Fixture f(true);
    f.device.crystalWorks = crystalWorks;
    f.incident();
    f.until("bno_phase_internal_samples");
    assert(f.recovery.oscLatched() && !f.find("osc_resume_ready"));
    f.until(crystalWorks ? "bno_phase_external_samples" : "bno_phase_fallback_samples");
    assert(f.recovery.oscLatched());
    f.tick(Acquisition::ReadError);
    assert(f.recovery.oscLatched() && !f.find("osc_resume_ready"));
    f.tick();
    assert(!f.recovery.oscLatched() && f.find("osc_resume_ready")->sampleSequence == f.trace.sampleSequence);
    f.incident();
    assert(f.recovery.oscLatched());
  }
}

void oscResumesAfterAutomaticRestartOnConsecutiveValidSamples() {
  Fixture f(true);
  f.recovery.retainOscMute();
  f.tick(Acquisition::ZeroQuaternion);
  f.tick();
  f.tick();
  f.tick(Acquisition::ReadError);
  f.tick();
  f.tick();
  assert(f.recovery.oscLatched() && !f.find("osc_resume_ready"));
  f.tick();
  assert(!f.recovery.oscLatched() && f.find("osc_resume_ready")->sampleSequence == 5);
}

void keepsOscMutedWhenLateSamplesCannotBeVerified() {
  Fixture f(true);
  f.device.powerUnavailable = true;
  f.incident();
  f.until("bno_phase_late_samples", Acquisition::ReadError);
  assert(f.recovery.trackerRestartDue() && f.recovery.oscLatched());
  // Model the restart budget already being used, with complete samples but
  // with the register configuration still unverifiable.
  f.tick();
  assert(!f.recovery.trackerRestartDue() && f.recovery.oscLatched());
  f.until("bno_phase_late_verify");
  assert(f.find("bno_phase_late_verify")->value == 0);
  for (unsigned i = 0; i < 10; ++i) f.tick();
  assert(f.recovery.trackerRestartDue() && f.recovery.oscLatched() && !f.find("osc_resume_ready"));
}

void trackerRestartIsLimitedToOneAttemptPerSession() {
  uint32_t rtcMarker = 0;
  TrackerRestart firstBoot(rtcMarker);
  firstBoot.begin(false);
  assert(!firstBoot.used() && firstBoot.claim() && firstBoot.used());
  assert(!firstBoot.claim());

  TrackerRestart warmBoot(rtcMarker);
  warmBoot.begin(true);
  assert(warmBoot.used() && !warmBoot.claim());
  Fixture f;
  f.recovery.retainOscMute();
  f.recovery.sample(f.clock.now, Acquisition::Valid);
  assert(f.recovery.oscLatched());

  TrackerRestart newSwitchSession(rtcMarker);
  newSwitchSession.begin(false);
  assert(!newSwitchSession.used() && newSwitchSession.claim());
}

void traceIsBoundedAndHttpGetsAnOpportunity() {
  RecoveryTrace::Storage storage{};
  RecoveryTrace trace(storage);
  trace.begin(0, 1, false);
  trace.observeHttp(1, true, true);
  assert(trace.allowHttp(1, true));
  trace.httpTick(1);
  assert(!trace.allowHttp(20000, false));
  assert(trace.allowHttp(20001, false) && trace.forcedHttpBudgets == 1);
  trace.observeHttp(100001, true, true);
  assert(!strcmp(trace.at(trace.newest()).name, "http_service_gap"));
  trace.httpTick(100010);
  assert(trace.maxHttpGapUs == 100009 && trace.httpTicks == 2);
  assert(!strcmp(trace.at(trace.newest()).name, "http_service_resumed"));
  for (unsigned index = 0; index < 80; ++index) trace.add(100011 + index, "event", index);
  assert(trace.newest() - trace.oldest() + 1 == RecoveryTrace::Capacity);
  assert(trace.at(trace.oldest()).value == 16 && trace.at(trace.newest()).value == 79);
}

void traceSurvivesSoftwareRestartUsbAndDeepSleepWake() {
  RecoveryTrace::Storage storage{};
  RecoveryTrace initial(storage);
  initial.begin(1, 1, false);
  initial.sampleSequence = 184;
  initial.sensorRestarted();
  initial.add(6000000, "bno_incident_confirmed");
  RecoveryTrace::PhaseResult phase{};
  phase.elapsedUs = 180000;
  phase.i2cErrors = 9;
  phase.failedRegister = OperationMode;
  initial.add(6180000, "bno_phase_internal_config", 0, phase);
  initial.add(8180000, "tracker_restart_requested");

  RecoveryTrace afterRestart(storage);
  afterRestart.begin(2, 3, true, true);
  assert(afterRestart.sensorRestarts() == 1);
  assert(afterRestart.retainedAtBoot == 4 && afterRestart.bootId == 5);
  assert(!strcmp(afterRestart.at(4).name, "tracker_restart_requested") && afterRestart.at(5).value == 3);
  assert(afterRestart.at(3).phase.elapsedUs == 180000 && afterRestart.at(3).phase.i2cErrors == 9);
  assert(afterRestart.at(3).phase.failedRegister == OperationMode);

  RecoveryTrace afterUsb(storage);
  afterUsb.begin(2, 11, true, true);
  assert(afterUsb.sensorRestarts() == 1);
  assert(afterUsb.retainedAtBoot == 5 && afterUsb.bootId == 6);
  assert(afterUsb.at(2).bootId == 1 && afterUsb.at(2).atUs == 6000000 && afterUsb.at(2).sampleSequence == 184);
  assert(afterUsb.at(6).bootId == 6 && afterUsb.at(6).value == 11 && afterUsb.sampleSequence == 0);

  RecoveryTrace afterButtonWake(storage);
  afterButtonWake.begin(3, 8, true);
  assert(afterButtonWake.sensorRestarts() == 0);
  assert(afterButtonWake.retainedAtBoot == 6 && afterButtonWake.bootId == 7);
  assert(afterButtonWake.at(6).value == 11 && afterButtonWake.at(7).value == 8);

  RecoveryTrace afterPowerLoss(storage);
  afterPowerLoss.begin(4, 1, false);
  assert(afterPowerLoss.retainedAtBoot == 0 && afterPowerLoss.newest() == 1);
}

void interruptedRtcWriteKeepsTheCommittedEvents() {
  RecoveryTrace::Storage storage{};
  RecoveryTrace initial(storage);
  initial.begin(0, 1, false);
  for (unsigned index = 1; index < RecoveryTrace::Capacity; ++index) initial.add(index, "sample");
  storage.events[0].id = 0;
  RecoveryTrace afterUsb(storage);
  afterUsb.begin(1, 11, true);
  assert(afterUsb.retainedAtBoot == RecoveryTrace::Capacity - 1);
  assert(afterUsb.oldest() == 2 && afterUsb.newest() == RecoveryTrace::Capacity + 1);
  assert(afterUsb.at(afterUsb.newest()).value == 11);
}

int main() {
  skipsWritingTheInternalClockWhenItIsAlreadySelected();
  waitsOnlyUntilTheInternalClockIsReadyDuringFallback();
  waitsForDelayedClockAndModeDespiteIntermittentI2c();
  acceptsLateCompleteSamplesAndRequiresContinuity();
  fallsBackToInternalClockWhenExternalClockTimesOut();
  detectsALaterSwitchBackToTheInternalClock();
  keepsLookingForLateSamplesBeforeRestarting();
  startupZerosDoNotStartRecovery();
  oscResumesOnFreshDataAfterVerifiedRecovery();
  oscResumesAfterAutomaticRestartOnConsecutiveValidSamples();
  keepsOscMutedWhenLateSamplesCannotBeVerified();
  trackerRestartIsLimitedToOneAttemptPerSession();
  traceIsBoundedAndHttpGetsAnOpportunity();
  traceSurvivesSoftwareRestartUsbAndDeepSleepWake();
  interruptedRtcWriteKeepsTheCommittedEvents();
}
