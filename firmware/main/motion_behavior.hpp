#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace motion {
enum class Mode:uint8_t {Idle, Awake, Surprise, Sleep};
struct Pose {Mode mode=Mode::Idle;int8_t gazeX=0,gazeY=0;};
inline const char* name(Mode m){switch(m){case Mode::Awake:return "awake";case Mode::Surprise:return "surprise";case Mode::Sleep:return "sleep";default:return "idle";}}
struct Vec {float x=0,y=0,z=1;};
inline float length(Vec v){return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);}
inline Vec diff(Vec a,Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
// Input acceleration is measured in g; timestamps in milliseconds. No
// microphone, gesture sensor, or persistent recording is needed.
class Behavior {
public:
 static constexpr uint32_t quietMs=30000, awakeMs=1500, surpriseMs=1250;
 bool valid()const{return valid_;}
 Pose pose()const{return p_;}
 float delta()const{return delta_;}
 void activity(uint32_t now){
   lastActivity_=now;peaks_=0;
   if(p_.mode==Mode::Sleep){p_.mode=Mode::Awake;effectUntil_=now+awakeMs;}
   else {p_.mode=Mode::Idle;effectUntil_=0;}
 }
 Pose sample(uint32_t now,Vec v) {
   if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))return p_;
   float mag=length(v);if(mag<.10f||mag>6.f)return p_;
   if(!valid_){valid_=true;last_=g_=anchor_=v;lastSample_=lastActivity_=now;return p_;}
   if(now-lastSample_>500){last_=g_=anchor_=v;lastSample_=now;peaks_=0;return p_;}
   lastSample_=now;
   delta_=length(diff(v,last_));last_=v;
   g_={.9f*g_.x+.1f*v.x,.9f*g_.y+.1f*v.y,.9f*g_.z+.1f*v.z};
   float tilt=length(diff(g_,anchor_));
   bool move=delta_>.10f||std::fabs(mag-1.f)>.13f||tilt>.14f;
   if(move){
     lastActivity_=now;
     if(tilt>.14f)anchor_=g_;
     if(p_.mode==Mode::Sleep){p_.mode=Mode::Awake;effectUntil_=now+awakeMs;}
   }
   // Separated strong impulses indicate a shake rather than sensor noise.
   if(peaks_&&now-firstPeak_>750)peaks_=0;
   if(delta_>.48f&&(!peaks_||now-lastPeak_>=80)){
     if(!peaks_)firstPeak_=now;
     ++peaks_;lastPeak_=now;
     if(peaks_>=2){p_.mode=Mode::Surprise;effectUntil_=now+surpriseMs;lastActivity_=now;peaks_=0;}
   }
   if((p_.mode==Mode::Awake||p_.mode==Mode::Surprise)&&int32_t(now-effectUntil_)>=0)p_.mode=Mode::Idle;
   if(p_.mode==Mode::Idle&&now-lastActivity_>=quietMs)p_.mode=Mode::Sleep;
   if(p_.mode==Mode::Sleep){p_.gazeX=p_.gazeY=0;}
   else if(std::fabs(mag-1.f)<.25f){
     p_.gazeX=static_cast<int8_t>(std::clamp(int(std::round(g_.x*5.f)),-5,5));
     p_.gazeY=static_cast<int8_t>(std::clamp(int(std::round(g_.y*5.f)),-5,5));
   }
   return p_;
 }
private:
 bool valid_=false;Pose p_{};Vec last_{},g_{},anchor_{};float delta_=0;
 uint32_t lastActivity_=0,lastSample_=0,firstPeak_=0,lastPeak_=0,effectUntil_=0;
 unsigned peaks_=0;
};
}
