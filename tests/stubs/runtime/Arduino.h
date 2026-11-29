#pragma once
#define AXIO_FAKE_RUNTIME_ARDUINO
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "hardware_config.h"
#ifndef INPUT
#define INPUT 0
#define INPUT_PULLUP 2
#define OUTPUT 1
#endif
#define RTC_DATA_ATTR
#define RTC_IRAM_ATTR
#if defined(ARDUINO_XIAO_ESP32S3)
constexpr int FakeLedPin=21,FakeLedActive=0;
#else
constexpr int FakeLedPin=3,FakeLedActive=1;
#endif
struct FakeDeviceControl {
  int switchLevel=1;unsigned buttonReads=0,switchReads=0,buttonModes=0,switchModes=0;
  int button=1,wakeMode=-1,wakeCause=0;unsigned adc=1950,restarts=0,sleeps=0;
  bool failWake=false,throwOnSleep=false,failRtc=false,rtcPullup=false,rtcPulldownDisabled=false;
  unsigned rtcDeinits=0;uint64_t rtcUs=0;
  int ledLevel=!FakeLedActive;bool ledOutput=false,ledHeld=false,deepSleepHold=false;
  unsigned ledWrites=0,ledOnTransitions=0;
  int resetReason=1;unsigned wakeDisables=0;
  bool extraWake=false,failDisableWake=false;
  void (*onDelay)(unsigned long)=nullptr;
};
inline FakeDeviceControl &fakeDeviceControl(){static FakeDeviceControl c;return c;}
inline void pinMode(int pin,int mode){
  auto &hw=fakeDeviceControl();
  if(pin==FakeLedPin)hw.ledOutput=mode==OUTPUT;
#if AXIO_BUTTON_PRESENT
  if(pin==BUTTON_PIN)++hw.buttonModes;
#endif
#if AXIO_SWITCH_PRESENT
  if(pin==POWER_SWITCH_PIN)++hw.switchModes;
#endif
}
inline void digitalWrite(int pin,int level){
  if(pin!=FakeLedPin)return;
  auto &hw=fakeDeviceControl();++hw.ledWrites;
  if(hw.ledLevel!=level&&level==FakeLedActive)++hw.ledOnTransitions;
  hw.ledLevel=level;
}
inline int digitalRead(int pin){
  auto &hw=fakeDeviceControl();
#if AXIO_SWITCH_PRESENT
  if(pin==POWER_SWITCH_PIN){++hw.switchReads;return hw.switchLevel;}
#else
  (void)pin;
#endif
  ++hw.buttonReads;return hw.button;
}
inline unsigned analogReadMilliVolts(int){return fakeDeviceControl().adc;}
struct FakeESP {
  unsigned getFreeHeap(){return 100000;}unsigned getMinFreeHeap(){return 50000;}
  unsigned getSketchSize(){return 1145629;}unsigned getFreeSketchSpace(){return 1310720;}
  void restart(){++fakeDeviceControl().restarts;}
};
extern FakeESP ESP;

inline void delay(unsigned long ms){
  auto &hw=fakeDeviceControl();hw.rtcUs+=uint64_t(ms)*1000;
  if(hw.onDelay)hw.onDelay(ms);
}
