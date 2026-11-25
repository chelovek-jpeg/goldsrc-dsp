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

        // s_dsp.c:736-747 writes the two inputs into the middle of the array first and then shifts
        // everything left with nine chained assignments, so the fresh sample ends up in rgsxlp_[3]
        // (counted again in the next sum) and rgsxlp_[4] receives an old right-channel tap. That
        // cross-channel leak is the reference sound; a clean per-channel shift is not.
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

    // The flutter in the Rust port is dead in the engine: sxmod1 and sxmod2 are 350 and 450 from
    // SX_Init (s_dsp.c:228-229), so `if (!sxmod1)` / `if (!sxmod2)` (:755, :761) never assign a
    // random target, sxamodl and sxamodr stay at their initial 255 (:222) and the slew (:767-775)
    // has nothing to do. What is left is the gain (255 * x) >> 8 on the way out (:764-765).
    if (room_mod > 0.0f) {
        left *= 255.0f / 256.0f;
        right *= 255.0f / 256.0f;
    }
}

} // namespace hldsp
