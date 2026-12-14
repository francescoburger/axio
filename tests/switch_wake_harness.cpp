#include <cassert>
#include <initializer_list>
#include "src/power/WakeRuntime.cpp"

struct FailClosedWait {};
int main(){
  auto &hw=fakeDeviceControl();
  for(int reason: {ESP_RST_UNKNOWN,ESP_RST_POWERON,ESP_RST_EXT,ESP_RST_SW,
                  ESP_RST_PANIC,ESP_RST_INT_WDT,ESP_RST_TASK_WDT,ESP_RST_WDT,
                  ESP_RST_BROWNOUT,ESP_RST_SDIO,ESP_RST_USB,ESP_RST_JTAG,ESP_RST_DEEPSLEEP}){
    for(int cause: {ESP_SLEEP_WAKEUP_UNDEFINED,ESP_SLEEP_WAKEUP_TIMER,2,7}){
      for(int level: {0,1}){
        hw=FakeDeviceControl();setupFeedbackLed();
        hw.resetReason=reason;hw.wakeCause=cause;hw.switchLevel=level;
        hw.button=0;hw.rtcUs=12345;buttonWakeTicks=UINT64_MAX;
        hw.throwOnSleep=true;hw.extraWake=true;
        bool slept=false;
        try{qualifyPowerWake();}catch(const FakeSleep &){slept=true;}
        assert(slept==(level==1));
        assert(hw.rtcUs==12345&&hw.buttonReads==0&&hw.buttonModes==0&&hw.ledOnTransitions==0);
        if(level==1)assert(hw.sleeps==1&&hw.wakeMode==0&&!hw.extraWake&&hw.ledHeld);
        else assert(hw.sleeps==0&&!hw.ledHeld);
      }
    }
  }
  // Failing to arm wake never starts the app, resets or loops through sleep.
  for(int failure=0;failure<3;++failure){
    hw=FakeDeviceControl();setupFeedbackLed();
    hw.failWake=failure==0;hw.failDisableWake=failure==1;
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    hw.failRtc=failure==2;
#else
    if(failure==2)continue;
#endif
    hw.onDelay=[](unsigned long ms){assert(ms==1000);throw FailClosedWait();};
    bool closed=false;
    try{qualifyPowerWake();}catch(const FailClosedWait &){closed=true;}
    assert(closed&&hw.sleeps==0&&hw.restarts==0&&hw.buttonReads==0);
  }
}
