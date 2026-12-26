#include "../firmware/main/motion_behavior.hpp"
#include <cassert>
#include <iostream>
int main(){
 using namespace motion;
 Behavior b;
 b.sample(0,{0,0,1});
 for(uint32_t t=40;t<=30000;t+=40)b.sample(t,{.004f,-.003f,1});
 assert(b.pose().mode==Mode::Sleep);
 b.sample(30040,{.26f,0,.96f});assert(b.pose().mode==Mode::Awake);
 for(uint32_t t=30080;t<=31600;t+=40)b.sample(t,{.3f,0,.95f});
 assert(b.pose().mode==Mode::Idle&&b.pose().gazeX>0);
 b.sample(31640,{1.0f,0,1});
 b.sample(31680,{.8f,0,1});
 b.sample(31720,{-.9f,0,1});
 assert(b.pose().mode==Mode::Surprise);
 for(uint32_t t=31760;t<=33200;t+=40)b.sample(t,{0,0,1});
 assert(b.pose().mode==Mode::Idle);
 b.activity(33200);
 for(uint32_t t=33240;t<63200;t+=40)b.sample(t,{0,0,1});
 assert(b.pose().mode==Mode::Idle);
 b.sample(63200,{0,0,1});assert(b.pose().mode==Mode::Sleep);
 b.activity(63201);assert(b.pose().mode==Mode::Awake);
 std::cout<<"PASS sleep, wake, tilt, shake and activity.\n";
}
