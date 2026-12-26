#include "../firmware/main/mic_status.hpp"
#include <cassert>
#include <cstdio>
int main(){
    using micui::Phase;
    micui::Control s;
    assert(!s.enabled()&&s.phase()==Phase::Off);
    s.enable(true);assert(s.enabled()&&s.phase()==Phase::Preparing);
    s.primed();assert(s.phase()==Phase::Ready);
    s.detected();assert(s.phase()==Phase::Capturing);
    s.stopped();assert(s.enabled()&&s.phase()==Phase::Preparing);
    s.primed();assert(s.phase()==Phase::Ready);
    s.enable(false);assert(!s.enabled()&&s.phase()==Phase::Off);
    s.primed();assert(s.phase()==Phase::Off);
    s.manualPrep();assert(s.phase()==Phase::Preparing);
    s.detected();assert(s.phase()==Phase::Capturing);
    s.stopped();assert(s.phase()==Phase::Off);
    s.enable(true);s.stopped();s.stopped();assert(s.phase()==Phase::Preparing);
    s.enable(false);assert(s.phase()==Phase::Off);
    puts("MIC_STATUS PASS enable, calibration, capture, stop, resume, manual capture");
}
