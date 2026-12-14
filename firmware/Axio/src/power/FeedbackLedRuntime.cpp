#include <Arduino.h>
#include "../../hardware_config.h"
#include "FeedbackLed.h"
#include "FeedbackLedRuntime.h"
#include <driver/gpio.h>
namespace {
axio::FeedbackLed feedback;
bool lit=false;
void output(){
  const bool next=feedback.on();
  if(next!=lit){digitalWrite(FEEDBACK_LED_PIN,next?FEEDBACK_LED_ACTIVE_LEVEL:!FEEDBACK_LED_ACTIVE_LEVEL);lit=next;}
}
}

void setupFeedbackLed(){
  if(FEEDBACK_LED_PIN<0)return;
  feedback.reset();lit=false;
  // Restore the inactive output before releasing the previous sleep hold.
  gpio_set_level(static_cast<gpio_num_t>(FEEDBACK_LED_PIN),!FEEDBACK_LED_ACTIVE_LEVEL);
  pinMode(FEEDBACK_LED_PIN,OUTPUT);
  gpio_hold_dis(static_cast<gpio_num_t>(FEEDBACK_LED_PIN));
  gpio_deep_sleep_hold_dis();
  digitalWrite(FEEDBACK_LED_PIN,!FEEDBACK_LED_ACTIVE_LEVEL);
}
void startFeedbackLed(uint32_t now){
  if(FEEDBACK_LED_PIN<0)return;
  feedback.startup(now);output();
}
void calibratedFeedbackLed(uint32_t now){
  if(FEEDBACK_LED_PIN<0)return;
  feedback.calibrated(now);output();
}
void tickFeedbackLed(uint32_t now){
  if(FEEDBACK_LED_PIN<0)return;
  feedback.tick(now);output();
}
void beginSleepFeedbackLed(uint32_t now){
  if(FEEDBACK_LED_PIN<0)return;
  feedback.shutdown(now);output();
}
bool sleepFeedbackLedReady(){
  return FEEDBACK_LED_PIN<0||feedback.sleepReady();
}
void cancelSleepFeedbackLed(){
  if(FEEDBACK_LED_PIN<0)return;
  feedback.reset();output();
}
void holdFeedbackLedOff(){
  if(FEEDBACK_LED_PIN<0)return;
  cancelSleepFeedbackLed();
  gpio_hold_en(static_cast<gpio_num_t>(FEEDBACK_LED_PIN));
  gpio_deep_sleep_hold_en();
}
