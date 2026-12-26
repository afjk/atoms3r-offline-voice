#pragma once
#include <cstdint>
#include "motion_behavior.hpp"
#include "mic_status.hpp"

namespace face {
enum class State : uint32_t { Idle, Listening, Thinking, Speaking, Error };
bool start();
void setVisible(bool enabled);
void set(State state);
void setMotion(motion::Pose pose);
void setMic(micui::Phase phase);
void prepareAudio();
void beginSpeech();
void finishSpeech(bool ok);
bool observePlayback();
}
