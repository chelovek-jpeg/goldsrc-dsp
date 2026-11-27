#include "room_amod.h"

namespace hldsp {

void Amod::apply_preset(const RoomPreset& p) {
    if (p.room_lp == 0.0f)
        rgsxlp_.fill(0.0f);
}

void Amod::process_sample(float& left, float& right, float room_lp, float room_mod) {
    if (room_lp > 0.0f) {
        const float l_in = left;
        const float r_in = right;
        const float left_out =
            (rgsxlp_[0] + rgsxlp_[1] + rgsxlp_[2] + rgsxlp_[3] + rgsxlp_[4] + l_in) / 4.0f;
        const float right_out =
            (rgsxlp_[5] + rgsxlp_[6] + rgsxlp_[7] + rgsxlp_[8] + rgsxlp_[9] + r_in) / 4.0f;

        // hw.dll.c:448043-448056 writes the two inputs into the middle of the array and shifts the rest,
        // so the fresh sample ends up in rgsxlp_[3] (counted again in the next sum) and rgsxlp_[4] receives
        // an old right-channel tap. That cross-channel leak is the reference sound; a clean per-channel
        // shift is not.
        rgsxlp_[4] = l_in;
        rgsxlp_[9] = r_in;
        rgsxlp_[0] = rgsxlp_[1];
        rgsxlp_[1] = rgsxlp_[2];
        rgsxlp_[2] = rgsxlp_[3];
        rgsxlp_[3] = rgsxlp_[4];
        rgsxlp_[4] = rgsxlp_[5];
        rgsxlp_[5] = rgsxlp_[6];
        rgsxlp_[6] = rgsxlp_[7];
        rgsxlp_[7] = rgsxlp_[8];
        rgsxlp_[8] = rgsxlp_[9];

        left = left_out;
        right = right_out;
    }

    // The flutter in the Rust port is dead in the engine: SX_Init gives the two periods 350 and 450 scaled
    // by the grid (hw.dll.c:448324-448325), so the `if (!sxmod1)` / `if (!sxmod2)` re-picks (:448063,
    // :448072) never fire, both gains keep the 255 SX_Init gave them (:448318-448321) and the slew
    // (:448078-448093) has nothing to do. What is left is the gain (255 * x) >> 8 (:448076-448077).
    if (room_mod > 0.0f) {
        left *= 255.0f / 256.0f;
        right *= 255.0f / 256.0f;
    }
}

} // namespace hldsp
