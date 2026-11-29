#include <cassert>
#include <string>
#include "src/web/DashboardService.h"
#include "src/power/PowerController.h"
#include "src/power/SleepButton.h"
struct Platform {
  bool busyValue=false,canSleepValue=true;unsigned networkStage=0,activated=0,ids=0,restarts=0,sleeps=0,commands=0;
  bool host(const char *){return true;}bool token(const char *){return true;}
  void session(char *p,size_t n){snprintf(p,n,"{\"token\":\"fixture\"}");}
  bool snapshot(char *p,size_t n){snprintf(p,n,"{}");return true;}
  bool sample(char *p,size_t n){snprintf(p,n,"{\"valid\":false}");return true;}
  void battery(char *p,size_t n){snprintf(p,n,"{\"percent\":null}");}
  void powerStatus(char *p,size_t n){snprintf(p,n,"{\"state\":\"idle\"}");}
  bool busy(){return busyValue;}const char *sleepError(){return canSleepValue?nullptr:"imu_unavailable";}
  const char *osc(const char *,bool){return nullptr;}
  const char *network(const char *,bool apply){if(apply)++networkStage;return nullptr;}
  const char *identity(const char *){++ids;return nullptr;}
  const char *command(const char *){++commands;return nullptr;}
  void activateNetwork(){++activated;}void activateIdentity(){++ids;}
  void power(bool sleep){sleep?++sleeps:++restarts;}
};
struct SensorPower {
  bool pressedValue=false,wake=true,failWrite=false,failRead=false,stopReady=true;
  bool feedbackReady=true;unsigned feedbackStarts=0;
  uint8_t op=12,power=0;unsigned stopped=0,slept=0,restarted=0,resumed=0;
  bool pressed(){return pressedValue;}bool prepareWake(){return wake;}
  bool read(uint8_t reg,uint8_t &v){if(failRead)return false;v=reg==0x3d?op:power;return true;}
  bool write(uint8_t reg,uint8_t v){if(failWrite)return false;if(reg==0x3d)op=v;else power=v;return true;}
  bool stop(){++stopped;return stopReady;}void sleep(){++slept;}void restart(){++restarted;}void resume(){++resumed;}
  void beginSleepFeedback(uint32_t){++feedbackStarts;}
  bool sleepFeedbackReady(){return feedbackReady;}
};
int main(){
  Platform p;axio::DashboardService<Platform> service(p);
  auto request=[&](const char *path,const char *json){std::string body=json;return service.handle(true,path,&body[0]);};
  assert(service.handle(false,"/?page=osc",nullptr).gzip);
  assert(service.handle(false,"/app.js",nullptr).size>1000);
  assert(request("/api/network/validate","{}").code==200&&p.networkStage==0);
  assert(request("/api/network/apply","{}").code==200&&p.networkStage==1&&p.activated==0);
  service.finished(true);assert(p.activated==1);
  request("/api/network/apply","{}");service.finished(false);assert(p.activated==2);
  assert(request("/api/control","{\"action\":\"sleep\",\"confirm\":false}").code==400);
  assert(request("/api/control","{\"action\":\"sleep\",\"confirm\":true}").code==200&&p.sleeps==0);
  service.finished(false);assert(p.sleeps==0); // Browser vanished: do not sleep.
  request("/api/control","{\"action\":\"sleep\",\"confirm\":true}");service.finished(true);assert(p.sleeps==1);
  p.canSleepValue=false;assert(request("/api/control","{\"action\":\"sleep\",\"confirm\":true}").code==400);
  request("/api/control","{\"action\":\"restart\",\"confirm\":true}");service.finished(true);assert(p.restarts==1);
  assert(request("/api/command","{\"command\":\"AP CREDENTIALS\"}").code==403&&p.commands==0);
  assert(request("/api/command","{\"command\":\"CALIBRATION\"}").code==200&&p.commands==1);
  assert(request("/api/command","{\"command\":\"CALIBRATION\",\"command\":\"CALIBRATION\"}").code==400);
  p.busyValue=true;assert(request("/api/identity","{\"id\":\"x\"}").code==409);p.busyValue=false;
  assert(request("/api/identity","{\"id\":\"x\",\"unknown\":0}").code==400);
  assert(request("/api/identity","{\"id\":\"x\"}").code==200);service.finished(true);assert(p.ids==2);
  // Deep Sleep: stable button release -> CONFIG -> SUSPEND readback -> stop -> sleep.
  SensorPower hw;axio::PowerController<SensorPower> power(hw);
  assert(power.request(true,0));power.tick(0);power.tick(99);assert(hw.op==12&&power.imuAllowed());
  power.tick(100);assert(hw.op==0&&!power.imuAllowed());power.tick(124);assert(hw.power==0);
  power.tick(125);assert(hw.power==2&&hw.stopped==0);power.tick(144);assert(hw.stopped==0);
  power.tick(145);power.tick(146);power.tick(147);power.tick(247);assert(hw.stopped==1&&hw.slept==1);
  // Held button, unsupported wake, I2C errors and delayed shutdown never enter sleep.
  SensorPower held;held.pressedValue=true;axio::PowerController<SensorPower> a(held);
  a.request(true,0);a.tick(3000);assert(a.error&&held.op==12&&held.slept==0);
  SensorPower noWake;noWake.wake=false;axio::PowerController<SensorPower> b(noWake);
  b.request(true,0);b.tick(0);b.tick(100);assert(b.error&&noWake.slept==0);
  SensorPower bad;axio::PowerController<SensorPower> c(bad);
  c.request(true,0);c.tick(0);c.tick(100);bad.failRead=true;c.tick(125);assert(c.error&&bad.slept==0);
  bad.failRead=false;c.tick(150);c.tick(175);assert(c.imuAllowed()&&bad.op==12&&bad.power==0);
  SensorPower slow;slow.stopReady=false;axio::PowerController<SensorPower> d(slow);
  d.request(true,0xfffffff0);d.tick(0xfffffff0);d.tick(84);d.tick(109);d.tick(129);d.tick(3130);
  assert(d.error&&slow.slept==0);d.tick(3155);d.tick(3180);assert(d.imuAllowed());
  SensorPower fail;axio::PowerController<SensorPower> e(fail);e.request(true,0);e.tick(0);fail.failWrite=true;e.tick(100);
  assert(!e.imuAllowed()&&fail.slept==0&&!e.transitioning()); // Explicit restart remains possible.
  assert(e.request(false,200));e.tick(300);assert(fail.restarted==1);
  // The physical confirmation uses the same checked power sequence as HTTP.
  SensorPower physical;axio::SleepButton button;axio::PowerController<SensorPower> f(physical);
  auto tickButton=[&](uint32_t now,bool pressed){
    physical.pressedValue=pressed;
    if(button.tick(now,pressed,!f.busy())==axio::SleepButton::Sleep)assert(f.request(true,now,false));
    f.tick(now);
  };
  tickButton(0,false);tickButton(30,false);tickButton(100,true);tickButton(130,true);
  tickButton(5099,true);assert(!f.busy()&&physical.op==12);
  tickButton(5100,true);assert(f.busy()&&physical.op==0&&physical.slept==0);
  tickButton(5125,true);tickButton(5145,true);tickButton(5146,true);
  assert(physical.pressedValue&&physical.slept==0&&physical.power==2&&physical.stopped==1);
  tickButton(10000,true);assert(!f.imuAllowed()&&physical.slept==0&&physical.stopped==1);
  tickButton(10010,false);tickButton(10050,true); // release bounce cannot enter sleep
  tickButton(10060,false);tickButton(10159,false);assert(physical.slept==0);
  tickButton(10160,false);assert(physical.slept==1&&physical.stopped==1);
  // Wake configuration can fail after shutdown; restore the sensor and radio.
  SensorPower late;axio::PowerController<SensorPower> g(late);
  late.pressedValue=true;assert(g.request(true,0,false));g.tick(0);g.tick(25);g.tick(45);
  g.tick(46);assert(late.stopped==1&&late.power==2&&late.slept==0);
  late.pressedValue=false;g.tick(50);late.wake=false;g.tick(150);
  assert(g.error&&late.slept==0&&late.resumed==1);
  g.tick(175);g.tick(200);assert(g.imuAllowed()&&late.power==0&&late.op==12);
  // A pending LED cue delays sleep without restarting the shutdown or
  // bypassing the final stable-release and wake-configuration checks.
  SensorPower led;led.feedbackReady=false;axio::PowerController<SensorPower> h(led);
  h.request(true,0,false);h.tick(0);h.tick(25);h.tick(45);h.tick(46);
  h.tick(47);h.tick(147);h.tick(1000);
  assert(led.feedbackStarts==1&&led.stopped==1&&led.slept==0&&!h.imuAllowed());
  led.feedbackReady=true;led.pressedValue=true;h.tick(1001);
  led.pressedValue=false;h.tick(1010);h.tick(1109);assert(led.slept==0);
  h.tick(1110);assert(led.slept==1&&led.feedbackStarts==1);
  // Switch OFF works without a sensor, button release, LED animation or a
  // cooperative radio. Keep errors explicit and do not resume services.
  SensorPower off;off.failRead=true;off.stopReady=false;
  off.pressedValue=true;off.feedbackReady=false;
  axio::PowerController<SensorPower> i(off);
  assert(i.request(true,0,false,true));i.tick(0);i.tick(1);
  assert(i.error&&off.slept==0&&off.stopped==1&&off.resumed==0);
  i.tick(3000);i.tick(3001);
  assert(off.slept==1&&off.feedbackStarts==0&&off.resumed==0);
  // A final wake setup failure stays explicit and cannot silently sleep.
  SensorPower noSwitchWake;axio::PowerController<SensorPower> j(noSwitchWake);
  j.request(true,0,false,true);j.tick(0);j.tick(25);j.tick(45);j.tick(46);
  noSwitchWake.wake=false;j.tick(47);j.tick(5000);
  assert(!strcmp(j.status(),"failed")&&j.error&&noSwitchWake.slept==0&&noSwitchWake.resumed==0);
  puts("PASS");
}
