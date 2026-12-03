#include "AxioRuntime.h"
#include <Arduino.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <esp_timer.h>
#include "core/BnoDevice.h"
#include "core/ImuManager.h"
#include "core/Scheduler.h"
#include "transport/LegacyTransport.h"
#include "transport/OscRuntime.h"
#include "connectivity/ConnectivityRuntime.h"
#include "diagnostics/UsbDiagnostics.h"
#include "web/DashboardRuntime.h"
#include "web/JsonWriter.h"
#include "power/WakeHold.h"
#include "power/FeedbackLedRuntime.h"
#include "core/BnoRecovery.h"
#include "power/TrackerRestart.h"

#if !ARDUINO_USB_CDC_ON_BOOT
#error "Axio USB diagnostics require USB CDC On Boot: Enabled"
#endif

#ifndef AXIO_BUILD_DEBUG
#define AXIO_BUILD_DEBUG 0
#endif
#ifndef AXIO_DEBUG_RESUME_OSC
#define AXIO_DEBUG_RESUME_OSC 0
#endif

namespace {
struct MonotonicClock {
  uint64_t nowUs() const { return uint64_t(esp_timer_get_time()); }
} monotonicClock;

axio::BnoDevice sensor;
axio::TrackerState tracker;
axio::Calibration calibration;
axio::Scheduler scheduler;
RTC_NOINIT_ATTR axio::RecoveryTrace::Storage retainedTrace;
axio::RecoveryTrace trace(retainedTrace);
constexpr bool ResumeOscAfterRecovery = !AXIO_BUILD_DEBUG || AXIO_DEBUG_RESUME_OSC;
axio::BnoRecovery recovery(trace, ResumeOscAfterRecovery);
bool awaitingOscDatagram = false;
#if AXIO_POWER_MODE == AXIO_POWER_SWITCH
RTC_NOINIT_ATTR uint32_t retainedTrackerRestart;
axio::TrackerRestart trackerRestart(retainedTrackerRestart);
#endif

void referenceCalibrated() { calibratedFeedbackLed(uint32_t(millis())); }
axio::ImuManager<axio::BnoDevice, MonotonicClock> imuManager(sensor, monotonicClock, tracker, calibration, referenceCalibrated);

bool calibrateReference() {
  return dashboardImuAllowed() && sensor.i2cAvailable() &&
         !recovery.blocksAcquisition() && !recovery.oscLatched() && imuManager.calibrateReference();
}
void legacyCalibration() { calibrateReference(); }

bool parseCursor(const char *text, uint64_t &cursor) {
  if (!*text) return false;
  for (; *text; ++text) {
    if (*text < '0' || *text > '9') return false;
    const unsigned digit = *text - '0';
    if (cursor > (UINT64_MAX - digit) / 10) return false;
    cursor = cursor * 10 + digit;
  }
  return true;
}

bool recoveryLogCommand(const char *id, const char *command, char *out) {
  static char data[4096];
  axio::JsonWriter writer(data, sizeof(data));
  if (!strcmp(command, "DEBUG STATUS")) {
    writer.add("{\"variant\":\"%s\",\"uptime_us\":%llu,\"reset_reason\":%u,\"recovery\":\"%s\",",
               AXIO_BUILD_DEBUG ? "AxioDebug" : "Axio", (unsigned long long)monotonicClock.nowUs(),
               unsigned(esp_reset_reason()), recovery.status());
    writer.add("\"sensor_restarts\":%lu,", (unsigned long)trace.sensorRestarts());
    writer.add("\"boot_id\":%lu,\"retained_events_at_boot\":%u,", (unsigned long)trace.bootId, trace.retainedAtBoot);
    writer.add("\"osc_latched_after_fault\":%s,", recovery.oscLatched() ? "true" : "false");
    writer.add("\"osc_auto_resume\":%s,", ResumeOscAfterRecovery ? "true" : "false");
#if AXIO_POWER_MODE == AXIO_POWER_SWITCH
    writer.add("\"tracker_restart_used\":%s,", trackerRestart.used() ? "true" : "false");
#endif
    writer.add("\"i2c_available\":%s,\"i2c_restarts\":%llu,",
               sensor.i2cAvailable() ? "true" : "false", (unsigned long long)recovery.busRestarts);
    writer.add("\"sample_sequence\":%llu,\"zero_quaternions\":%llu,\"bus_read_errors\":%llu,\"recovery_attempts\":%llu,\"recoveries\":%llu,",
               (unsigned long long)trace.sampleSequence, (unsigned long long)recovery.zeroSamples,
               (unsigned long long)recovery.busFailures, (unsigned long long)recovery.attempts,
               (unsigned long long)recovery.recovered);
    writer.add("\"http_eligible\":%s,\"http_listening\":%s,\"http_ticks\":%llu,\"last_http_tick_us\":%llu,\"max_http_gap_us\":%llu,\"forced_http_budgets\":%llu,",
               trace.httpEligible ? "true" : "false", trace.httpListening ? "true" : "false",
               (unsigned long long)trace.httpTicks, (unsigned long long)trace.lastHttpTickUs,
               (unsigned long long)trace.maxHttpGapUs, (unsigned long long)trace.forcedHttpBudgets);
    writer.add("\"osc_datagrams\":%llu,\"oldest_event\":%llu,\"newest_event\":%llu}",
               (unsigned long long)oscDatagrams(), (unsigned long long)trace.oldest(), (unsigned long long)trace.newest());
  } else if (!strcmp(command, "DEBUG EVENTS") || !strncmp(command, "DEBUG EVENTS ", 13)) {
    uint64_t after = 0;
    if (command[12] && !parseCursor(command + 13, after)) {
      axio::SerialProtocol::reply(out, id, "invalid_event_cursor");
      return true;
    }
    const uint64_t oldest = trace.oldest(), newest = trace.newest();
    if (after > newest) {
      axio::SerialProtocol::reply(out, id, "event_cursor_ahead_of_log");
      return true;
    }
    const bool lost = after < oldest - 1;
    const uint64_t first = lost ? oldest : after + 1;
    writer.add("{\"lost_older_events\":%s,\"events\":[", lost ? "true" : "false");
    uint64_t cursor = first;
    for (; cursor <= newest && cursor - first < trace.PageSize; ++cursor) {
      const auto &event = trace.at(cursor);
      writer.add("%s{\"id\":%lu,\"boot_id\":%lu,\"uptime_us\":%llu,\"event\":\"%s\",\"value\":%ld,\"sample_sequence\":%llu,\"last_http_tick_us\":%llu",
                 cursor == first ? "" : ",", (unsigned long)event.id, (unsigned long)event.bootId, (unsigned long long)event.atUs,
                 event.name, long(event.value), (unsigned long long)event.sampleSequence, (unsigned long long)event.lastHttpTickUs);
      const auto &phase = event.phase;
      if (phase.elapsedUs) {
        const char *clock = (phase.clockSelect < 0 || phase.clockStatus < 0) ? "unknown" :
                            (phase.clockStatus & 1) ? "settling" :
                            (phase.clockSelect & axio::ExternalClock) ? "external" : "internal";
        writer.add(",\"elapsed_us\":%lu,\"i2c_errors\":%u,\"valid_samples\":%u,\"zero_samples\":%u,"
                   "\"opr_mode\":%d,\"sys_status\":%d,\"sys_err\":%d,\"clock_source\":\"%s\","
                   "\"sys_trigger\":%d,\"sys_clk_status\":%d,\"failed_register\":%d,\"failed_value\":%d",
                   (unsigned long)phase.elapsedUs, unsigned(phase.i2cErrors), unsigned(phase.validSamples),
                   unsigned(phase.zeroSamples), int(phase.operationMode), int(phase.systemStatus),
                   int(phase.systemError), clock, int(phase.clockSelect), int(phase.clockStatus),
                   int(phase.failedRegister), int(phase.failedValue));
      }
      writer.add("}");
    }
    writer.add("],\"next_after\":%llu,\"more\":%s}", (unsigned long long)(cursor - 1), cursor <= newest ? "true" : "false");
  } else {
    return false;
  }
  axio::SerialProtocol::reply(out, id, writer.ok ? nullptr : "debug_reply_too_large", data);
  return true;
}

struct DiagnosticPlatform {
  uint64_t nowUs() { return monotonicClock.nowUs(); }
  axio::RuntimeStatus status() { return oscRuntimeStatus(); }
  bool configCommand(const char *id, char *command, char *out) {
    if (recoveryLogCommand(id, command, out)) return true;
#if AXIO_BUILD_DEBUG
    if (!strcmp(command, "AP REKEY")) {
      axio::SerialProtocol::reply(out, id, "debug_configuration_read_only");
      return true;
    }
#endif
    return connectivityCommand(id, command, out) || oscConfigCommand(id, command, out);
  }
  void connectivityJson(char *out, size_t cap) { ::connectivityJson(out, cap); }
  void resetMetrics() { resetOscMetrics(); }
  void metricsJson(char *out, size_t cap) { oscMetricsJson(out, cap); }
  bool calibrate() { return dashboardImuAllowed() && calibrateOscRuntime(); }
} diagnosticPlatform;

axio::DiagnosticService<DiagnosticPlatform> diagnosticService(tracker, diagnosticPlatform);
axio::UsbDiagnostics<decltype(diagnosticService)> usbDiagnostics(diagnosticService);

void acquireSample(bool running) {
  if (tracker.sensor == axio::SensorStatus::InitFailed) return;
  const bool wasBlocked = recovery.blocksAcquisition();
  if (running) recovery.tick(sensor, monotonicClock);
  if (wasBlocked || recovery.blocksAcquisition() || !sensor.i2cAvailable()) return;

  const uint64_t acquireStart = monotonicClock.nowUs();
  if (!imuManager.acquire()) {
    if (running) {
      const bool wasMuted = recovery.oscLatched();
      recovery.sample(monotonicClock.nowUs(), sensor.failure());
      tracker.oscRecoveryPaused = recovery.oscLatched();
      if (!wasMuted && recovery.oscLatched()) {
        awaitingOscDatagram = false;
        stopOscRuntime();
      }
    }
    return;
  }

  const uint64_t start = monotonicClock.nowUs();
  auto &metrics = tracker.diagnostics;
  metrics.lastProcessUs = start - acquireStart - metrics.lastReadUs;
  if (metrics.lastProcessUs > metrics.maxProcessUs) metrics.maxProcessUs = metrics.lastProcessUs;
  trace.sampleSequence = tracker.latest.sequence;
#if AXIO_POWER_MODE == AXIO_POWER_SWITCH
  if (trace.sampleSequence == 1 && trackerRestart.used()) trace.add(start, "tracker_restart_samples_valid");
#endif
  const bool wasMuted = recovery.oscLatched();
  if (running) recovery.sample(start, axio::Acquisition::Valid);
  tracker.oscRecoveryPaused = recovery.oscLatched();
  if (!recovery.oscLatched()) {
    if (wasMuted) awaitingOscDatagram = true;
    const uint64_t before = awaitingOscDatagram ? oscDatagrams() : 0;
    tickOscRuntime(tracker.latest, start);
    metrics.sent(monotonicClock.nowUs() - start);
    if (awaitingOscDatagram && oscDatagrams() != before) {
      trace.add(monotonicClock.nowUs(), "osc_first_datagram_after_recovery");
      awaitingOscDatagram = false;
    }
  }
}
}

void setupAxio() {
  setupFeedbackLed();
  const auto resetReason = esp_reset_reason();
  const bool warmRestart = resetReason == ESP_RST_SW || resetReason == ESP_RST_USB ||
                           resetReason == ESP_RST_PANIC || resetReason == ESP_RST_INT_WDT ||
                           resetReason == ESP_RST_TASK_WDT || resetReason == ESP_RST_WDT;
  trace.begin(monotonicClock.nowUs(), int32_t(resetReason),
              warmRestart || resetReason == ESP_RST_DEEPSLEEP, warmRestart);
#if AXIO_POWER_MODE == AXIO_POWER_SWITCH
  trackerRestart.begin(warmRestart);
  if (trackerRestart.used()) {
    recovery.retainOscMute();
    trace.add(monotonicClock.nowUs(), "tracker_restart_guard_active");
  }
#endif
  qualifyPowerWake();
  setCpuFrequencyMhz(160);
  prepareDashboardFlashInfo();
  Serial.setRxBufferSize(decltype(usbDiagnostics)::RxCapacity);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  if (AXIO_BUILD_DEBUG) Serial.println("# AxioDebug");
  setupLegacyTransport(legacyCalibration);
  imuManager.begin();
  trace.add(monotonicClock.nowUs(), tracker.sensor == axio::SensorStatus::InitFailed ? "bno_init_failed" : "bno_init_ready");
  setupConnectivity();
  setupOscRuntime(calibrateReference);
  tracker.oscRecoveryPaused = recovery.oscLatched();
  setupDashboard(tracker, sensor, []() { diagnosticService.resetMetricsNow(); },
                 []() -> uint64_t { return diagnosticService.windowUs(); }, &trace);
  if (tracker.oscRecoveryPaused) stopOscRuntime();
  diagnosticService.startWindow();
  startFeedbackLed(uint32_t(millis()));
}

void loopAxio() {
  const bool running = dashboardNetworkAllowed();
  if (running) tickConnectivity();
  else recovery.cancel(monotonicClock.nowUs());
  if (dashboardImuAllowed() && scheduler.due(uint32_t(millis()))) acquireSample(running);
  if (dashboardImuAllowed() && !recovery.oscLatched()) pollOscRuntime();
  usbDiagnostics.poll(Serial, uint32_t(millis()));
  const bool normalBudget = scheduler.remaining(uint32_t(millis())) >= 3;
  tickDashboard(trace.allowHttp(monotonicClock.nowUs(), normalBudget));
#if AXIO_POWER_MODE == AXIO_POWER_SWITCH
  const uint64_t now = monotonicClock.nowUs();
  if (dashboardNetworkAllowed() && recovery.trackerRestartDue() && trackerRestart.claim()) {
    trace.add(now, "tracker_restart_requested");
    ESP.restart();
  }
#endif
}
