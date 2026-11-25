#pragma once

#include <array>

#include "room_preset.h"

namespace hldsp {

// src/dsp/room_amod.rs
class Amod {
public:
    void apply_preset(const RoomPreset& p);
    void process_sample(float& left, float& right, float room_lp, float room_mod);

private:
    static constexpr int kMaxLp = 10;

    std::array<float, kMaxLp> rgsxlp_{};
};

} // namespace hldsp
