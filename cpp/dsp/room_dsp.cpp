#include "room_dsp.h"

namespace hldsp {

RoomDspState::RoomDspState(float sample_rate)
    : sample_rate_(sample_rate),
      reverb_(sample_rate),
      mono_delay_(sample_rate),
      stereo_delay_(sample_rate) {}

void RoomDspState::set_alpha(bool alpha) {
    // Building the Alpha state fresh is also what keeps the two engines from sharing anything: the float
    // lines below stay empty because apply_preset never reaches them while Alpha is picked.
    if (alpha)
        alpha_room_.emplace(sample_rate_);
    else
        alpha_room_.reset();
}

void RoomDspState::apply_preset(const RoomPreset& p) {
    if (alpha_room_) {
        alpha_room_->apply_preset(p);
        return;
    }

    amod_.apply_preset(p);
    reverb_.apply_preset(p);
    mono_delay_.apply_preset(p);
    stereo_delay_.apply_preset(p);
}

void RoomDspState::process_sample_pair(float& left, float& right, const RoomPreset& p) {
    if (alpha_room_) {
        alpha_room_->process_sample_pair(left, right);
        return;
    }

    amod_.process_sample(left, right, p.room_lp, p.room_mod);
    reverb_.process_sample(left, right, p.room_size, rand_seed_);
    mono_delay_.process_sample(left, right);
    stereo_delay_.process_sample(left, right, p.room_left, rand_seed_);
}

void RoomDspState::process_stereo(float* l_buf, float* r_buf, size_t n, const RoomPreset& p) {
    for (size_t i = 0; i < n; ++i)
        process_sample_pair(l_buf[i], r_buf[i], p);
}

} // namespace hldsp
