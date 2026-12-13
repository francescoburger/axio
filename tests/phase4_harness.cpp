#include <cassert>
#include <string>
#include <algorithm>
#include "src/power/Battery.h"
#include "src/power/SleepButton.h"
#include "src/power/WakeHold.h"
#include "src/web/ImageSize.h"
#include "src/web/DashboardHttp.h"
struct Socket {
  std::string input,output;size_t offset=0;bool accepted=false,closed=false;
  bool acceptClient(){if(accepted)return false;accepted=true;return true;}
  int read(char *out,size_t cap){size_t n=std::min(cap,input.size()-offset);input.copy(out,n,offset);offset+=n;return n;}
  int write(const char *data,size_t n){n=std::min(n,size_t(17));output.append(data,n);return n;}
  void closeClient(){closed=true;}void closeServer(){}
};
struct Service {
  struct Result {unsigned code;const char *type,*body;size_t size;bool gzip;};
  unsigned calls=0;
  bool host(const char *p){return !strcmp(p,"192.168.1.15");}
  bool token(const char *p){return !strcmp(p,"test-token");}
  Result handle(bool,const char *,char *){++calls;return {200,"application/json","{\"ok\":true}",11,false};}
};
int main(){
  uint8_t image[128]={};image[0]=0xe9;image[1]=1;image[23]=1;image[28]=16;
  auto read=[&](uint32_t offset,uint8_t *out,size_t n){if(offset+n>sizeof(image))return false;memcpy(out,image+offset,n);return true;};
  assert(axio::imageSize(read,sizeof(image))==96);
  image[28]=255;assert(!axio::imageSize(read,sizeof(image)));
  image[28]=16;image[1]=17;assert(!axio::imageSize(read,sizeof(image)));
  axio::Battery battery;unsigned reads=0;
  auto adc=[&](){++reads;return 1950u;};
  for(unsigned i=0;i<16;++i){battery.tick(i*63,adc);battery.tick(i*63,adc);}
  assert(reads==16 && battery.available && battery.voltage>3.899 && battery.voltage<3.901);

  axio::Battery intermittent;
  uint32_t nextRead = 0;
  auto sampleBattery = [&](uint32_t millivolts) {
    intermittent.tick(nextRead, [=]() { return millivolts; });
    nextRead += 63;
  };
  sampleBattery(0);
  intermittent.tick(62, []() -> uint32_t {
    assert(false && "A failed conversion must still respect the sampling interval");
    return 0;
  });
  for (unsigned i = 0; i < 15; ++i) sampleBattery(1950);
  assert(!intermittent.available);
  sampleBattery(1950);
  assert(intermittent.available && intermittent.voltage > 3.899 && intermittent.voltage < 3.901);

  const float lastGoodVoltage = intermittent.voltage;
  for (unsigned i = 0; i < 15; ++i) sampleBattery(1900);
  for (unsigned i = 0; i < 16; ++i) sampleBattery(0);
  assert(intermittent.available && intermittent.voltage == lastGoodVoltage);
  sampleBattery(1900);
  assert(intermittent.available && intermittent.voltage > 3.799 && intermittent.voltage < 3.801);

  // Wraparound does not cause a burst of ADC reads.
  axio::Battery wrap;reads=0;wrap.tick(0xfffffff0,adc);wrap.tick(20,adc);assert(reads==1);wrap.tick(47,adc);assert(reads==2);
  using Button=axio::SleepButton;
  Button button;
  assert(button.tick(0,true,true)==Button::None);
  assert(button.tick(7000,true,true)==Button::None);
  assert(button.tick(7010,false,true)==Button::None);
  assert(button.tick(7040,false,true)==Button::None); // wake release ignored
  auto press=[&](uint32_t start,uint32_t duration,Button::Event expected){
    assert(button.tick(start,true,true)==Button::None);
    assert(button.tick(start+30,true,true)==Button::None);
    if(duration>=Button::HoldMs){
      assert(button.tick(start+Button::HoldMs-1,true,true)==Button::None);
      assert(button.tick(start+Button::HoldMs,true,true)==Button::Sleep);
      assert(button.tick(start+duration,true,true)==Button::None);
    }
    assert(button.tick(start+duration,false,true)==Button::None);
    assert(button.tick(start+duration+29,false,true)==Button::None);
    assert(button.tick(start+duration+30,false,true)==(duration>=Button::HoldMs?Button::None:expected));
    assert(button.tick(start+duration+60,false,true)==Button::None);
  };
  // Bounce, short press, exact sleep boundary and no duplicate events.
  assert(button.tick(7100,true,true)==Button::None);
  assert(button.tick(7110,false,true)==Button::None);
  assert(button.tick(7140,false,true)==Button::None);
  press(7200,100,Button::Calibrate);
  press(7500,4999,Button::Calibrate);
  press(13000,5000,Button::Sleep);
  assert(button.tick(19000,true,true)==Button::None);
  assert(button.tick(19030,true,true)==Button::None);
  assert(button.tick(20000,true,false)==Button::None);
  assert(button.tick(25000,true,true)==Button::None);
  assert(button.tick(25100,false,true)==Button::None);
  assert(button.tick(25130,false,true)==Button::None); // busy gesture discarded
  press(26000,5001,Button::Sleep);
  Button wrapButton;
  assert(wrapButton.tick(0xffffff00,false,true)==Button::None);
  assert(wrapButton.tick(0xffffff1e,false,true)==Button::None);
  assert(wrapButton.tick(0xffffff40,true,true)==Button::None);
  assert(wrapButton.tick(0xffffff5e,true,true)==Button::None);
  assert(wrapButton.tick(4808,false,true)==Button::None);
  assert(wrapButton.tick(4838,false,true)==Button::Sleep);
  axio::WakeHold wake;
  assert(wake.tick(900000,true)==axio::WakeHold::Waiting); // includes boot
  assert(wake.tick(1599999,false)==axio::WakeHold::Waiting);
  assert(wake.tick(1629999,false)==axio::WakeHold::Rejected);
  axio::WakeHold accepted;
  assert(accepted.tick(1599999,true)==axio::WakeHold::Waiting);
  assert(accepted.tick(1600000,true)==axio::WakeHold::Accepted);
  axio::WakeHold bounce;
  assert(bounce.tick(1000000,false)==axio::WakeHold::Waiting);
  assert(bounce.tick(1001000,true)==axio::WakeHold::Waiting);
  assert(bounce.tick(1600000,true)==axio::WakeHold::Accepted);
  for(unsigned mode=0;mode<6;++mode) {
    Socket socket;Service service;axio::DashboardHttp<Socket,Service> http(socket,service);
    const char *host=mode==1?"evil.test":"192.168.1.15";
    socket.input="GET /api/status HTTP/1.1\r\nHost: "+std::string(host)+"\r\n\r\n";
    if(mode==2)socket.input="POST /api/control HTTP/1.1\r\nHost: 192.168.1.15\r\nContent-Length: 2\r\nContent-Type: application/json\r\nX-Axio-Token: test-token\r\n\r\n{}";
    if(mode==3)socket.input="POST /api/control HTTP/1.1\r\nHost: 192.168.1.15\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}";
    if(mode==4)socket.input="GET / HTTP/1.1\r\nHost: 192.168.1.15\r\nOrigin: http://evil.test\r\n\r\n";
    if(mode==5)socket.input="POST /api/control HTTP/1.1\r\nHost: 192.168.1.15\r\nContent-Length: 2\r\nContent-Length: 2\r\nContent-Type: application/json\r\nX-Axio-Token: test-token\r\n\r\n{}";
    for(unsigned t=0;t<1000&&!socket.closed;++t)http.tick(t);
    assert(socket.closed);assert(service.calls==unsigned(mode==0||mode==2));
    assert(socket.output.find(mode==0||mode==2?"200 OK":"Error")!=std::string::npos);
  }
  Socket slow;Service service;axio::DashboardHttp<Socket,Service> http(slow,service);http.tick(0xfffffff0);http.tick(4984);assert(slow.closed && service.calls==0);
}
