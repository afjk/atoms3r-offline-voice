#pragma once
#include <cstdint>

// Input is M5Unified's debounced BtnA state. Never fire short on press:
// a long hold produces precisely one toggle and no conversation on release.
struct ButtonGesture {
    enum class Action { None, Talk, Toggle };
    static constexpr uint32_t longMs=800;
    bool held=false, toggled=false, inhibit=false;
    uint32_t start=0;
    Action update(bool pressed,uint32_t now) {
        if(inhibit){if(!pressed) inhibit=false;return Action::None;}
        if(pressed){
            if(!held){held=true;toggled=false;start=now;}
            if(!toggled&&uint32_t(now-start)>=longMs){toggled=true;return Action::Toggle;}
            return Action::None;
        }
        if(!held)return Action::None;
        held=false;
        if(toggled)return Action::None;
        return uint32_t(now-start)>=longMs?Action::Toggle:Action::Talk;
    }
    // A press started in a blocking inference/playback or boot is ignored
    // until released: no unintentional next turn or display change.
    void resetAfterBusy(bool pressed){held=toggled=false;inhibit=pressed;}
};
