#pragma once

#include <cstdint>

#include "delay_line.h"
#include "room_preset.h"

namespace hldsp {

// src/dsp/room_delay.rs
class MonoDelay {
public:
    explicit MonoDelay(float sample_rate);

    void apply_preset(const RoomPreset& p);
    void process_sample(float& left, float& right);

private:
    DelayLine dly_;
    float sample_rate_ = 44100.0f;
    // The engine's sxdly_delay mirror: DLY_CheckNewDelayVal rebuilds the line only when its own cvar
    // moved. Below any real value, so the first row arms the line.
    float delay_prev_ = -1.0f;
};

class StereoDelay {
public:
    explicit StereoDelay(float sample_rate);

    void apply_preset(const RoomPreset& p);
    void process_sample(float& left, float& right, float room_left, uint32_t& rand_seed);

private:
    DelayLine dly_;
    float sample_rate_ = 44100.0f;
};

} // namespace hldsp
