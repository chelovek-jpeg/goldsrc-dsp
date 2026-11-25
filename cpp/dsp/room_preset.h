#pragma once

#include <cmath>
#include <cstdint>

namespace hldsp {

// src/dsp/room_preset.rs
struct RoomPreset {
    float room_lp = 0.0f;
    float room_mod = 0.0f;
    float room_size = 0.0f;
    float room_refl = 0.0f;
    float room_rvblp = 0.0f;
    float room_delay = 0.0f;
    float room_feedback = 0.0f;
    float room_dlylp = 0.0f;
    float room_left = 0.0f;

    bool differs_from(const RoomPreset& o) const {
        constexpr float E = 1e-6f;
        return std::fabs(room_lp - o.room_lp) > E || std::fabs(room_mod - o.room_mod) > E ||
               std::fabs(room_size - o.room_size) > E || std::fabs(room_refl - o.room_refl) > E ||
               std::fabs(room_rvblp - o.room_rvblp) > E ||
               std::fabs(room_delay - o.room_delay) > E ||
               std::fabs(room_feedback - o.room_feedback) > E ||
               std::fabs(room_dlylp - o.room_dlylp) > E || std::fabs(room_left - o.room_left) > E;
    }
};

inline float clip(float v) { return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v); }

// GoldSrc/rgsxpre linear congruential generator; the seed is shared by every stage
// of the chain, so the call order in the process loop is part of the output.
inline unsigned char rand_u8(uint32_t& seed) {
    seed = seed * 1103515245u + 12345u;
    return static_cast<unsigned char>((seed >> 16) & 0xffu);
}

} // namespace hldsp
