#pragma once

#include <cstdint>

#include "delay_line.h"
#include "room_preset.h"

namespace hldsp {

// src/dsp/room_reverb.rs
class Reverb {
public:
    explicit Reverb(float sample_rate);

    void apply_preset(const RoomPreset& p);
    void process_sample(float& left, float& right, float room_size, uint32_t& rand_seed);

private:
    static float do_reverb_one(DelayLine& dly, float vlr, uint32_t& rand_seed);

    DelayLine dly_[2];
    float sample_rate_ = 44100.0f;
    // The engine's sxrvb_size mirror: RVB_CheckNewReverbVal re-arms the lines only when it moved.
    // Below any real value, so the first row arms them.
    float size_prev_ = -1.0f;
};

} // namespace hldsp
