// Face animation is entirely independent of recognition, inference, and TTS.
// The mouth follows the post-volume PCM returned by the I2S TX DMA EOF ISR.
#include "face_ui.hpp"
#include <M5Unified.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "esp_timer.h"
#include "esp_attr.h"
#include "driver/i2s_common.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
using face::State;
static std::atomic<uint32_t> requested{uint32_t(State::Idle)};
// ESP32-S3's C++ atomics are not guaranteed lock-free. Keep ISR/task
// exchange in DRAM under a FreeRTOS spinlock instead of using libatomic.
struct AudioStats {
  uint32_t armed=0,attached=0,frames=0,voiced=0;
  uint32_t lastFrame=0,firstVoice=0,lastVoice=0;
  uint32_t latestPower=0,framePeak=0,maxPower=0,dmaBytes=0;
};
static DRAM_ATTR AudioStats audio;
static DRAM_ATTR portMUX_TYPE audioMux=portMUX_INITIALIZER_UNLOCKED;
static AudioStats snapshot(bool takePeak=false){
  portENTER_CRITICAL(&audioMux);
  const AudioStats a=audio;
  if(takePeak)audio.framePeak=0;
  portEXIT_CRITICAL(&audioMux);
  return a;
}
static std::atomic<uint32_t> ticks{0}, drawn{0}, openFrames{0}, firstOpen{0}, lastOpen{0}, finalClose{0};
static std::atomic<uint32_t> maxGap{0}, maxDraw{0}, firstTick{0};
constexpr uint32_t voicePower=9; // (48 PCM RMS)^2, after downshift by 4
constexpr uint32_t intervalUs=33333;
static uint32_t timeUs() { return static_cast<uint32_t>(esp_timer_get_time()); }
static void updateMax(std::atomic<uint32_t>& dst,uint32_t v) {
  uint32_t old=dst.load(std::memory_order_relaxed);
  while(old<v && !dst.compare_exchange_weak(old,v,std::memory_order_relaxed)) {}
}
static bool IRAM_ATTR dmaSent(i2s_chan_handle_t,i2s_event_data_t* event,void*) {
  if(!event||!event->dma_buf) return false;
  portENTER_CRITICAL_ISR(&audioMux);
  const bool isArmed=audio.armed!=0;
  portEXIT_CRITICAL_ISR(&audioMux);
  if(!isArmed)return false;
  // Read every fourth signed 16-bit sample from the actual buffer that the
  // I2S TX DMA just finished sending. No floating point, allocation or UI work in ISR.
  const int16_t* pcm=static_cast<const int16_t*>(event->dma_buf);
  const size_t n=event->size/sizeof(int16_t);
  uint32_t total=0,count=0;
  for(size_t i=0;i<n;i+=4) {int32_t x=pcm[i]/16;total+=uint32_t(x*x);++count;}
  const uint32_t p=count?total/count:0;
  const uint32_t t=timeUs();
  portENTER_CRITICAL_ISR(&audioMux);
  if(audio.armed){
    audio.dmaBytes=event->size;audio.latestPower=p;
    if(audio.framePeak<p)audio.framePeak=p;
    if(audio.maxPower<p)audio.maxPower=p;
    audio.lastFrame=t;++audio.frames;
    if(p>=voicePower){
      ++audio.voiced;if(!audio.firstVoice)audio.firstVoice=t;audio.lastVoice=t;
    }
  }
  portEXIT_CRITICAL_ISR(&audioMux);
  return false;
}
static const char* stateName(State s) {
  switch(s){case State::Idle:return "idle";case State::Listening:return "listening";
    case State::Thinking:return "thinking";case State::Speaking:return "speaking";default:return "error";}
}
constexpr uint16_t rgb(uint8_t r,uint8_t g,uint8_t b) {
  return ((r&0xf8)<<8)|((g&0xfc)<<3)|(b>>3);
}
constexpr uint16_t bg=rgb(8,15,28), head=rgb(23,38,59), rim=rgb(46,74,96);
constexpr uint16_t light=rgb(171,250,236), pupil=rgb(20,44,54), blush=rgb(234,116,137);
constexpr uint16_t mouth=rgb(9,17,30), tongue=rgb(240,131,151), soft=rgb(106,190,201);
struct Pose{State state;int gazeX,gazeY,eyeH,open,dot;};
static bool same(const Pose&a,const Pose&b){
  return a.state==b.state&&a.gazeX==b.gazeX&&a.gazeY==b.gazeY&&a.eyeH==b.eyeH&&a.open==b.open&&a.dot==b.dot;
}
template<typename G> static void draw(G& g,const Pose& p){
  g.fillScreen(bg);
  g.fillRoundRect(5,5,118,118,28,rim);
  g.fillRoundRect(7,7,114,114,26,head);
  const uint16_t accent=p.state==State::Listening?rgb(102,204,250):
      p.state==State::Thinking?rgb(247,207,118):
      p.state==State::Error?rgb(240,121,132):rgb(140,235,211);
  g.fillRoundRect(47,11,34,4,2,accent);
  // Rounded eyes with gently moving pupils; ground the eyes at one height
  // while blink height changes, which prevents floating eye artifacts.
  for(int cx: {39,89}) {
    int y=48-p.eyeH/2;
    g.fillRoundRect(cx-14,y,28,p.eyeH,std::min(12,p.eyeH/2),light);
    if(p.eyeH>=15){
      int px=cx+p.gazeX,py=48+p.gazeY;
      int r=p.state==State::Listening?7:6;
      g.fillCircle(px,py,r,pupil);
      g.fillCircle(px-2,py-2,2,TFT_WHITE);
    }
    if(p.state==State::Thinking)g.fillRoundRect(cx-9,25,18,3,1,soft);
  }
  // Soft cheeks, not text or status labels.
  g.fillRoundRect(19,70,17,5,2,blush);
  g.fillRoundRect(92,70,17,5,2,blush);
  if(p.state==State::Speaking&&p.open>0){
    int h=std::max(3,p.open/2),w=9+p.open/5;
    g.fillEllipse(64,88,w+2,h+2,soft);
    g.fillEllipse(64,88,w,h,mouth);
    if(h>=5)g.fillEllipse(64,88+h/2-1,std::max(2,w-4),std::max(2,h/3),tongue);
  }else if(p.state==State::Listening){
    g.fillEllipse(64,87,7,5,soft);g.fillEllipse(64,87,5,3,mouth);
  }else if(p.state==State::Thinking){
    g.fillRoundRect(56,87,16,4,2,soft);
  }else if(p.state==State::Error){
    g.fillEllipse(64,92,11,6,soft);g.fillRect(51,92,26,8,head);
  }else{
    g.fillEllipse(64,84,13,8,soft);g.fillRect(50,76,28,10,head);
  }
  if(p.state==State::Thinking||p.state==State::Listening){
    for(int i=0;i<3;++i)g.fillCircle(54+i*10,108,(i==p.dot)?3:2,(i==p.dot)?accent:rim);
  }else{
    g.fillCircle(64,108,3,accent);
  }
}
static void uiTask(void*) {
  M5Canvas canvas(&M5.Display);
  canvas.setPsram(true);canvas.setColorDepth(16);
  const bool sprite=canvas.createSprite(128,128)!=nullptr;
  printf("FACE_UI ready sprite=%d frame_target_ms=33\n",int(sprite));fflush(stdout);
  Pose previous{State::Error,99,99,0,0,99};
  uint32_t nextBlink=timeUs()+2500000,blinkEnd=0,lastTick=0;
  int dynamicPeak=420;
  State rendered=State::Error;
  TickType_t wake=xTaskGetTickCount();
  for(;;) {
    const uint32_t t=timeUs();
    const State st=State(requested.load(std::memory_order_relaxed));
    const uint32_t phase=t/150000;
    if(int32_t(t-nextBlink)>=0){blinkEnd=t+115000;nextBlink=t+3100000+(t%1700000);}
    const bool blink=blinkEnd&&int32_t(blinkEnd-t)>0;
    Pose p{st,0,0,blink?4:31,0,-1};
    if(st==State::Idle){p.gazeX=int((t/1400000)%3)-1;p.gazeX*=3;}
    if(st==State::Listening){p.eyeH=blink?4:36;p.gazeX=(int(phase%5)-2)*2;p.gazeY=1;p.dot=(t/220000)%3;}
    if(st==State::Thinking){p.gazeY=-5;p.gazeX=((t/300000)%2)?4:-4;p.eyeH=blink?4:28;p.dot=(t/170000)%3;}
    if(st==State::Speaking){
      const auto a=snapshot(true);
      uint32_t power=a.framePeak;
      if(a.lastFrame && t-a.lastFrame<42000)power=std::max(power,a.latestPower);
      if(!a.armed||!a.lastVoice||t-a.lastVoice>39000)power=0;
      int rms=int(std::sqrt(float(power))*16.f);
      dynamicPeak=std::max({420,rms,dynamicPeak-std::max(4,dynamicPeak/22)});
      p.open=power>=voicePower?std::clamp(4+22*rms/dynamicPeak,4,26):0;
      p.gazeX=((t/650000)%2)?1:-1;
      ticks.fetch_add(1,std::memory_order_relaxed);
      if(lastTick)updateMax(maxGap,t-lastTick);
      else firstTick.store(t,std::memory_order_relaxed);
      lastTick=t;
    }else{dynamicPeak=420;lastTick=0;}
    if(!same(p,previous)){
      const uint32_t a=timeUs();
      if(sprite){draw(canvas,p);canvas.pushSprite(0,0);}
      else{M5.Display.startWrite();draw(M5.Display,p);M5.Display.endWrite();}
      M5.Display.display(); M5.Display.waitDMA(); M5.Display.waitDisplay();
      const uint32_t end=timeUs();
      if(st==State::Speaking){drawn.fetch_add(1,std::memory_order_relaxed);updateMax(maxDraw,end-a);}
      if(st==State::Speaking&&p.open>0){
        openFrames.fetch_add(1,std::memory_order_relaxed);
        uint32_t zero=0;firstOpen.compare_exchange_strong(zero,end,std::memory_order_relaxed);
        lastOpen.store(end,std::memory_order_relaxed);
      }
      if(previous.open>0&&p.open==0){finalClose.store(end,std::memory_order_relaxed);}
      if(st!=rendered){
        printf("FACE_RENDER state=%s t_ms=%lu draw_us=%lu\n",stateName(st),(unsigned long)(end/1000),(unsigned long)(end-a));fflush(stdout);
        if(rendered==State::Speaking&&st!=State::Speaking){
          const uint32_t last=snapshot().lastVoice,closed=finalClose.load();
          printf("FACE_END state=%s closed_ms=%u last_voice_ms=%u idle_draw_ms=%u close_lag_ms=%d\n",stateName(st),unsigned(closed/1000),unsigned(last/1000),unsigned(end/1000),closed&&last?int(int32_t(closed-last)/1000):-1);fflush(stdout);
        }
        rendered=st;
      }
      previous=p;
    }
    vTaskDelayUntil(&wake,pdMS_TO_TICKS(33));
  }
}
}

// Observe ONLY the speaker TX channel before it's enabled. The mic RX
// channel is untouched. The installed M5Unified uses no other TX callback.
extern "C" esp_err_t __real_i2s_channel_enable(i2s_chan_handle_t);
extern "C" esp_err_t __wrap_i2s_channel_enable(i2s_chan_handle_t handle){
  i2s_chan_info_t info{};
  if(i2s_channel_get_info(handle,&info)==ESP_OK && info.dir==I2S_DIR_TX && !info.is_enabled){
    i2s_event_callbacks_t cb{};cb.on_sent=dmaSent;
    const esp_err_t e=i2s_channel_register_event_callback(handle,&cb,nullptr);
    portENTER_CRITICAL(&audioMux);
    audio.attached=e==ESP_OK;const bool isArmed=audio.armed!=0;
    portEXIT_CRITICAL(&audioMux);
    if(isArmed){printf("FACE_DMA_ATTACH ok=%d total_bytes=%u\n",int(e==ESP_OK),(unsigned)info.total_dma_buf_size);fflush(stdout);}
  }
  return __real_i2s_channel_enable(handle);
}
namespace face {
bool start(){return xTaskCreatePinnedToCore(uiTask,"face-ui",8192,nullptr,1,nullptr,1)==pdPASS;}
void set(State state){
  if(requested.exchange(uint32_t(state),std::memory_order_relaxed)!=uint32_t(state)){
    printf("FACE_STATE state=%s t_ms=%lu\n",stateName(state),(unsigned long)(timeUs()/1000));fflush(stdout);
  }
}
void prepareAudio(){
  portENTER_CRITICAL(&audioMux);audio=AudioStats{};portEXIT_CRITICAL(&audioMux);
  ticks=0;drawn=0;openFrames=0;
  firstOpen=0;lastOpen=0;finalClose=0;maxGap=0;maxDraw=0;firstTick=0;
}
void beginSpeech(){portENTER_CRITICAL(&audioMux);audio.armed=1;portEXIT_CRITICAL(&audioMux);set(State::Speaking);}
bool observePlayback(){return snapshot().attached!=0;}
void finishSpeech(bool ok){
  portENTER_CRITICAL(&audioMux);audio.armed=0;portEXIT_CRITICAL(&audioMux);
  const auto a=snapshot();
  set(ok?State::Idle:State::Error);
  const uint32_t f=a.firstVoice,m=firstOpen.load(),l=a.lastVoice,c=finalClose.load();
  printf("FACE_AUDIO attached=%u dma_frames=%u voiced_frames=%u dma_bytes=%u max_rms=%u ui_ticks=%u drawn=%u mouth_open_frames=%u max_gap_ms=%u max_draw_us=%u first_voice_ms=%u first_mouth_ms=%u onset_lag_ms=%d last_voice_ms=%u last_close_ms=%u\n",
    unsigned(a.attached),unsigned(a.frames),unsigned(a.voiced),unsigned(a.dmaBytes),
    unsigned(std::sqrt(float(a.maxPower))*16.f),unsigned(ticks.load()),unsigned(drawn.load()),
    unsigned(openFrames.load()),unsigned(maxGap.load()/1000),unsigned(maxDraw.load()),
    unsigned(f/1000),unsigned(m/1000),(f&&m)?int(int32_t(m-f)/1000):-1,unsigned(l/1000),unsigned(c/1000));
  fflush(stdout);
}
}
