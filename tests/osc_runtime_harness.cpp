#include <iostream>
#include <string>
#include <cassert>
#include "WiFi.h"
#include "WiFiUdp.h"
#include "Preferences.h"
#include "esp_timer.h"
#include "src/transport/OscRuntime.h"
#include "src/diagnostics/SerialProtocol.h"
#include "src/osc/Codec.h"
FakeWiFi WiFi;
std::map<std::string,std::vector<uint8_t>> fakeNvs;
bool failNvs=false,failListener=false;
axio::RuntimeStatus legacyRuntimeStatus(){return axio::RuntimeStatus();}
unsigned calibrationCalls=0;bool calibrationOk=true;
bool calibrate(){++calibrationCalls;return calibrationOk;}
struct Platform {
  uint64_t nowUs(){return esp_timer_get_time();}
  axio::RuntimeStatus status(){return oscRuntimeStatus();}
  bool calibrate(){return calibrateOscRuntime();}
  bool configCommand(const char *id,char *cmd,char *out){return oscConfigCommand(id,cmd,out);}
  void resetMetrics(){resetOscMetrics();}
  void metricsJson(char *out,size_t cap){oscMetricsJson(out,cap);}
};
void testApTransition() {
  using namespace axio::osc;
  Config config;
  setPreset("Custom", config);
  const IPAddress receiver(192,168,4,50);
  for (unsigned i = 0; i < 4; ++i) config.destinations[0].ip[i] = receiver[i];
  config.destinations[0].port = 9000;
  auto apply = [&]() {
    char json[MaxConfig+1], command[MaxConfig+20], out[axio::SerialProtocol::MaxReply];
    assert(serialize(config, json, sizeof(json)));
    snprintf(command, sizeof(command), "CONFIG APPLY %s", json);
    assert(oscConfigCommand("osc", command, out) && strstr(out, "\"ok\":true"));
  };
  apply();
  axio::Sample sample;
  sample.valid = true;
  auto tick = [&]() {
    fakeMillis() += 10;
    ++sample.sequence;
    tickOscRuntime(sample, uint64_t(fakeMillis()) * 1000);
    pollOscRuntime();
  };
  auto &udp = fakeUdp();
  tick();
  assert(udp.sends == 1 && udp.bound.size() == 1 && udp.lastLocalPort == config.listenPort);
  const auto staBytes = udp.lastSent;

  WiFi.link = 0;
  WiFi.enableAP(true);
  udp.failAll = true;
  tick();
  assert(udp.sends == 1 && udp.bound.empty());
  udp.failAll = false;
  tick();
  assert(udp.sends == 1 && udp.bound.empty());
  fakeMillis() += 1000;
  const unsigned polls = udp.polls;
  tick();
  assert(oscRuntimeCanSend() && udp.sends == 2 && udp.lastSent == staBytes);
  assert(udp.bound.size() == 1 && udp.bound.begin()->second == uint32_t(WiFi.apIp));
  assert(udp.lastLocalPort == 0 && udp.lastDestination == uint32_t(receiver));
  assert(udp.lastDestinationPort == 9000 && udp.polls == polls);

  // A listener edit during fallback takes effect when STA returns.
  config.listenPort = 19000;
  apply();
  assert(udp.bound.size() == 1 && oscListenPort() == 19000);

  WiFi.link = WL_CONNECTED;
  tick();
  assert(!oscRuntimeCanSend() && udp.sends == 2 && udp.bound.empty() && udp.polls == polls);

  WiFi.enableAP(false);
  tick();
  assert(oscRuntimeCanSend() && udp.sends == 3 && udp.lastLocalPort == 19000);
  assert(udp.bound.size() == 1 && udp.bound.begin()->second == uint32_t(WiFi.ip));
  assert(udp.polls == polls + 1);
}
int main(int argc,char **argv) {
  setupOscRuntime(calibrate);
  if (argc > 1 && std::string(argv[1]) == "--ap-transition") {
    testApTransition();
    return 0;
  }
  if(argc>1&&std::string(argv[1])=="--pd-calibration"){
    using namespace axio::osc;
    Config c;strcpy(c.calibrationAddress,"/cal");strcpy(c.ackAddress,"/calok");c.ackEnabled=true;
    Editor editor;assert(!compileEditor(editor,c,c));
    char json[MaxConfig+1],command[MaxConfig+20],out[axio::SerialProtocol::MaxReply];
    assert(serialize(c,json,sizeof(json)));snprintf(command,sizeof(command),"CONFIG APPLY %s",json);
    assert(oscConfigCommand("pd",command,out)&&strstr(out,"\"ok\":true"));
    assert(!strcmp(oscConfiguration().calibrationAddress,"/cal")&&oscConfiguration().ackEnabled);
    auto receive=[&](const Packet &packet){fakeUdp().incoming.push_back({16889,std::vector<uint8_t>(packet.data,packet.data+packet.size)});pollOscRuntime();};
    Packet ack;ack.string("/calok");ack.string(",i");ack.integer(1);
    for(const char *tag:{",f",",i",","}){
      Packet message;message.string("/cal");message.string(tag);
      if(tag[1])message.integer(tag[1]=='f'?0x3f800000u:1u);
      unsigned calls=calibrationCalls,sends=fakeUdp().sends;
      receive(message);assert(calibrationCalls==calls+1&&fakeUdp().sends==sends+1);
      assert(fakeUdp().lastSent==std::vector<uint8_t>(ack.data,ack.data+ack.size));
    }
    Packet message;message.string("/cal");message.string(",f");message.integer(0x3f800000u);
    unsigned calls=calibrationCalls,sends=fakeUdp().sends;
    calibrationOk=false;receive(message);assert(calibrationCalls==calls+1&&fakeUdp().sends==sends);calibrationOk=true;
    Packet wrong;wrong.string("/other");wrong.string(",f");wrong.integer(0x3f800000u);
    calls=calibrationCalls;receive(wrong);assert(calibrationCalls==calls);
    Packet truncated=message;--truncated.size;receive(truncated);assert(calibrationCalls==calls);
    fakeUdp().incoming.push_back({16889,std::vector<uint8_t>(MaxPacket+1,0)});pollOscRuntime();assert(calibrationCalls==calls);
    WiFi.enableAP(true);receive(message);assert(calibrationCalls==calls);fakeUdp().incoming.clear();WiFi.enableAP(false);
    receive(message);assert(calibrationCalls==calls+1);
    std::cout<<"PASS: Pure Data numeric calibration, persisted config, UDP poll, callback and acknowledgement\n";return 0;
  }
  if(argc>1){failNvs=std::string(argv[1])=="--fail-nvs";failListener=std::string(argv[1])=="--fail-listener";}
  Platform platform;axio::TrackerState tracker;
  axio::DiagnosticService<Platform> service(tracker,platform);
  axio::SerialProtocol protocol;char out[axio::SerialProtocol::MaxReply];
  std::string line;
  while(std::getline(std::cin,line)) {
    if(line=="@REBOOT"){setupOscRuntime(calibrate);continue;}
    for(char c:line)protocol.feed(c,0,service,out);
    if(protocol.feed('\n',0,service,out))std::cout<<out;
  }
}
