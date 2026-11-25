#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "alpha_room.h"
#include "room_amod.h"
#include "room_delay.h"
#include "room_preset.h"
#include "room_reverb.h"

namespace hldsp {

// src/dsp/room.rs
class RoomDspState {
public:
    explicit RoomDspState(float sample_rate);

    void apply_preset(const RoomPreset& p);
    void process_sample_pair(float& left, float& right, const RoomPreset& p);
    void process_stereo(float* l_buf, float* r_buf, size_t n, const RoomPreset& p);
    // Half-Life Alpha 0.52 is a different room engine, not a stage of this one: picking it replaces the
    // float chain below with the 16 bit one from re-ALPHA's snd_mix.c, built on this chain's rate.
    void set_alpha(bool alpha);

private:
    uint32_t rand_seed_ = 12345;
    // shm->speed for the Alpha engine, which sizes its lines and periods exactly like these stages do.
    float sample_rate_;
    Amod amod_;
    Reverb reverb_;
    MonoDelay mono_delay_;
    StereoDelay stereo_delay_;
    std::optional<AlphaRoomState> alpha_room_;
};

} // namespace hldsp
