#pragma once
#include <cstdint>
namespace micui {
enum class Phase : uint8_t { Off, Preparing, Ready, Capturing };
inline const char* name(Phase p){
    switch(p){case Phase::Off:return "off";case Phase::Preparing:return "preparing";case Phase::Ready:return "ready";default:return "capturing";}
}
// A session may be enabled while its detector is temporarily unavailable.
class Control {
    bool enabled_=false;
    Phase phase_=Phase::Off;
public:
    bool enabled() const {return enabled_;}
    Phase phase() const {return phase_;}
    void enable(bool on){enabled_=on;stopped();}
    void stopped(){phase_=enabled_?Phase::Preparing:Phase::Off;}
    void primed(){if(enabled_)phase_=Phase::Ready;}
    void detected(){phase_=Phase::Capturing;}
    void manualPrep(){phase_=Phase::Preparing;}
};
}
