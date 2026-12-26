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
static std::atomic<uint32_t> micPhase{uint32_t(micui::Phase::Off)};
static std::atomic<uint32_t> motionPose{(8u<<8)|(8u<<16)};
static std::atomic<bool> visible{true},visibleAck{true};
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
// Concept 01 "Soft companion": native 128x128 layout and palette
// presented to the user in the design gallery. No bitmaps or fonts.
constexpr uint16_t bg=rgb(6,16,21), head=rgb(20,35,49);
constexpr uint16_t light=rgb(219,245,230), pupil=rgb(25,58,67);
constexpr uint16_t blush=rgb(219,128,148), tongue=rgb(231,147,163);
struct Pose{State state;int gazeX,gazeY,eyeH,open,dot;motion::Mode motion=motion::Mode::Idle;micui::Phase mic=micui::Phase::Off;};
static bool same(const Pose&a,const Pose&b){
  return a.state==b.state&&a.gazeX==b.gazeX&&a.gazeY==b.gazeY&&a.eyeH==b.eyeH&&a.open==b.open&&a.dot==b.dot&&a.motion==b.motion&&a.mic==b.mic;
}
template<typename G> static void draw(G& g,const Pose& p){
  g.fillScreen(bg);
  g.fillRoundRect(4,4,120,120,24,head);
  for(int cx: {37,91}) {
    if(p.eyeH<=4){
      g.fillRoundRect(cx-17,54,35,4,2,light);
    }else{
      g.fillEllipse(cx,56,18,p.eyeH/2,light);
      const int ph=std::clamp(p.eyeH/2-3,3,12);
      const int px=cx+p.gazeX,py=56+std::clamp(p.gazeY,-p.eyeH/2+ph,p.eyeH/2-ph);
      g.fillEllipse(px,py,8,ph,pupil);
      g.fillEllipse(px-2,py-std::min(ph/2,4),2,std::min(ph/2,3),rgb(255,250,250));
    }
  }
  // Status cue remains visible even during motion-linked sleep/surprise.
  if(p.state==State::Idle||p.state==State::Error){
    if(p.mic==micui::Phase::Ready)g.fillCircle(64,19,5,rgb(105,237,148));
    else if(p.mic==micui::Phase::Preparing)g.drawCircle(64,19,5,rgb(255,194,91));
    else if(p.mic==micui::Phase::Off)g.fillRoundRect(59,18,10,3,1,rgb(105,128,135));
  }
  g.fillEllipse(19,83,9,4,blush);
  g.fillEllipse(109,83,9,4,blush);
  if(p.state==State::Speaking&&p.open>0){
    const int h=std::clamp(p.open,5,24);
    const int w=std::min(32,18+h/2);
    g.fillRoundRect(64-w/2,97-h/2,w,h,std::min(11,h/2),light);
    if(h>=10)g.fillEllipse(64,96+h/2-3,std::min(8,w/3),std::min(4,h/5),tongue);
  }else if(p.state==State::Listening){
    g.fillRoundRect(58,89,12,8,4,light);
    for(int i=0;i<3;++i)g.fillCircle(58+i*7,19,2,i==p.dot?rgb(109,222,255):rgb(69,131,156));
  }else if(p.state==State::Thinking){
    g.fillEllipse(66,94,5,4,light);
    for(int i=0;i<3;++i)g.fillCircle(58+i*7,19,2,i==p.dot?rgb(255,206,116):rgb(163,135,82));
  }else if(p.motion==motion::Mode::Sleep){
    g.fillRoundRect(58,96,12,3,1,light);
    g.fillRoundRect(97,25,10,2,1,light);g.drawLine(106,25,98,35,light);g.fillRoundRect(97,35,10,2,1,light);
  }else if(p.motion==motion::Mode::Surprise){
    g.fillEllipse(64,95,10,12,light);g.fillEllipse(64,95,6,7,head);
  }else if(p.state==State::Error){
    for(int x=-12;x<=12;++x)g.fillCircle(64+x,96+(x*x)/24,2,blush);
  }else{
    // Quadratic-like smile, 24px wide and six pixels deep.
    for(int x=-12;x<=12;++x)g.fillCircle(64+x,98-(x*x)/24,2,light);
  }
}
static void uiTask(void*) {
  M5Canvas canvas(&M5.Display);
  canvas.setPsram(true);canvas.setColorDepth(16);
  const bool sprite=canvas.createSprite(128,128)!=nullptr;
  printf("FACE_UI ready sprite=%d frame_target_ms=33\n",int(sprite));fflush(stdout);
  Pose previous{State::Error,99,99,0,0,99};
  uint32_t nextBlink=timeUs()+2500000,blinkEnd=0,lastTick=0;
  int dynamicPeak=220;
  State rendered=State::Error;
  TickType_t wake=xTaskGetTickCount();
  for(;;) {
    const bool showFace=visible.load(std::memory_order_acquire);
    if(!showFace){
      // Publish acknowledgment after any previous display transfer is complete.
      visibleAck.store(false,std::memory_order_release);
      previous=Pose{State::Error,99,99,0,0,99};
      rendered=State::Error;lastTick=0;
      vTaskDelayUntil(&wake,pdMS_TO_TICKS(33));
      continue;
    }
    visibleAck.store(true,std::memory_order_release);
    const uint32_t t=timeUs();
    const State st=State(requested.load(std::memory_order_relaxed));
    const uint32_t phase=t/150000;
    if(int32_t(t-nextBlink)>=0){blinkEnd=t+115000;nextBlink=t+3100000+(t%1700000);}
    const bool blink=blinkEnd&&int32_t(blinkEnd-t)>0;
    Pose p{st,0,0,blink?4:44,0,-1};
    p.mic=micui::Phase(micPhase.load(std::memory_order_relaxed));
    if(st==State::Idle){
      if(!blink&&p.mic==micui::Phase::Off)p.eyeH=22;
      else if(!blink&&p.mic==micui::Phase::Preparing)p.eyeH=32;
      uint32_t m=motionPose.load(std::memory_order_relaxed);p.motion=motion::Mode(m&255);
      p.gazeX=int((m>>8)&255)-8;p.gazeY=int((m>>16)&255)-8;
      if(p.motion==motion::Mode::Sleep){p.eyeH=4;p.gazeX=p.gazeY=0;}
      else if(p.motion==motion::Mode::Surprise){p.eyeH=48;p.gazeX=p.gazeY=0;}
      else if(p.motion==motion::Mode::Awake){p.eyeH=46;}
      else if(!p.gazeX&&!p.gazeY){p.gazeX=(int((t/1400000)%3)-1)*3;}
    }
    if(st==State::Listening){p.eyeH=blink?4:46;p.gazeX=(int(phase%5)-2)*2;p.gazeY=1;p.dot=(t/220000)%3;}
    if(st==State::Thinking){p.gazeY=-8;p.gazeX=((t/300000)%2)?3:1;p.eyeH=blink?4:44;p.dot=(t/170000)%3;}
    if(st==State::Speaking){
      const auto a=snapshot(true);
      uint32_t power=a.framePeak;
      if(a.lastFrame && t-a.lastFrame<42000)power=std::max(power,a.latestPower);
      if(!a.armed||!a.lastVoice||t-a.lastVoice>39000)power=0;
      int rms=int(std::sqrt(float(power))*16.f);
      dynamicPeak=std::max({220,rms,dynamicPeak-std::max(4,dynamicPeak/22)});
      p.open=power>=voicePower?std::clamp(4+22*rms/dynamicPeak,4,26):0;
      p.gazeX=((t/650000)%2)?1:-1;
      ticks.fetch_add(1,std::memory_order_relaxed);
      if(lastTick)updateMax(maxGap,t-lastTick);
      else firstTick.store(t,std::memory_order_relaxed);
      lastTick=t;
    }else{dynamicPeak=220;lastTick=0;}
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
      if(p.mic!=previous.mic||previous.gazeX==99){printf("FACE_MIC mode=%s state=%s t_ms=%lu\n",micui::name(p.mic),stateName(st),(unsigned long)(end/1000));fflush(stdout);}
      if(p.motion!=previous.motion){printf("FACE_MOTION state=%s t_ms=%lu\n",motion::name(p.motion),(unsigned long)(end/1000));fflush(stdout);}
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
void setVisible(bool enabled){
  visible.store(enabled,std::memory_order_release);
  while(visibleAck.load(std::memory_order_acquire)!=enabled) vTaskDelay(1);
}
void set(State state){
  if(requested.exchange(uint32_t(state),std::memory_order_relaxed)!=uint32_t(state)){
    printf("FACE_STATE state=%s t_ms=%lu\n",stateName(state),(unsigned long)(timeUs()/1000));fflush(stdout);
  }
}
void setMic(micui::Phase phase){micPhase.store(uint32_t(phase),std::memory_order_relaxed);}
void setMotion(motion::Pose p){
  const uint32_t packed=uint32_t(p.mode)|(uint32_t(int(p.gazeX)+8)<<8)|(uint32_t(int(p.gazeY)+8)<<16);
  motionPose.store(packed,std::memory_order_relaxed);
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
