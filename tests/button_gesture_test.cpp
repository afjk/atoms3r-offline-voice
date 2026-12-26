#include "../firmware/main/button_gesture.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>
using A=ButtonGesture::Action;
static void press(uint32_t duration, A want) {
    ButtonGesture g;
    unsigned talk=0,toggle=0;
    auto add=[&](A a){talk+=a==A::Talk;toggle+=a==A::Toggle;};
    for(unsigned t=0;t<duration;t+=20) add(g.update(true,t));
    add(g.update(false,duration));
    add(g.update(false,duration+20));
    assert(talk==(want==A::Talk));assert(toggle==(want==A::Toggle));
}
int main(){
    for(uint32_t ms: {40u,100u,780u,799u})press(ms,A::Talk);
    for(uint32_t ms: {800u,801u,900u,4000u})press(ms,A::Toggle);
    ButtonGesture g;
    assert(g.update(false,10)==A::None);
    g.resetAfterBusy(true);
    assert(g.update(true,1000)==A::None);
    assert(g.update(true,3000)==A::None);
    assert(g.update(false,4000)==A::None);
    assert(g.update(true,5000)==A::None);
    assert(g.update(false,5100)==A::Talk);
    assert(g.update(true,6000)==A::None);
    assert(g.update(true,6800)==A::Toggle);
    assert(g.update(true,6900)==A::None);
    assert(g.update(false,7000)==A::None);
    assert(g.update(true,8000)==A::None);
    assert(g.update(false,8100)==A::Talk);
    g.resetAfterBusy(false);
    assert(g.update(true,0xffffff00u)==A::None);
    assert(g.update(true,0x220u)==A::Toggle);
    assert(g.update(false,0x230u)==A::None);
    puts("PASS 8 durations, hold-release suppression, busy suppression, back-to-back, timer wrap");
}
