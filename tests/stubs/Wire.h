#pragma once
#include <stdint.h>
struct FakeWire {
  int sda=-1, scl=-1;
  uint32_t clock=100000;
  bool ready=false, failBegin=false, failEnd=false;
  bool begin(int a, int b, uint32_t frequency=0) {
    if (failBegin) return false;
    sda=a; scl=b; clock=frequency?frequency:100000; ready=true;
    return true;
  }
  bool end() { if (failEnd) return false; ready=false; return true; }
  uint32_t getClock() const { return ready?clock:0; }
};
extern FakeWire Wire;
struct FakeSerial {
  void print(const char*) {}
  void println(const char*) {}
};
extern FakeSerial Serial;
extern unsigned long waited;
#ifndef AXIO_FAKE_RUNTIME_ARDUINO
inline void delay(unsigned long ms) { waited+=ms; }
#endif
