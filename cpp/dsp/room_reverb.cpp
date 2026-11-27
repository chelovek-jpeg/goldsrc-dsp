#include "room_reverb.h"

#include <cmath>

namespace hldsp {

namespace {
constexpr float kMaxReverbDelay = 0.1f;
constexpr int32_t kReverbXfade = 32;
} // namespace

Reverb::Reverb(float sample_rate) : sample_rate_(sample_rate) {}

void Reverb::apply_preset(const RoomPreset& p) {
    // RVB_CheckNewReverbVal (hw.dll.c:447946-447996) calls RVB_SetUpDly for both lines only when sxrvb_size
    // moved: the lengths, the mod periods and the crossfade hang off that one cvar, so refl or rvblp must not
    // re-arm anything. size_prev_ is latched before the branch, like the cvar itself.
    if (p.room_size != size_prev_) {
        size_prev_ = p.room_size;
        const float sr = sample_rate_;
        if (p.room_size > 0.0f) {
            dly_[0].ensure_max_capacity(kMaxReverbDelay, sr);
            dly_[1].ensure_max_capacity(kMaxReverbDelay, sr);

            dly_[0].reconfigure_delay_sec(p.room_size, kMaxReverbDelay, sr, kReverbXfade);
            dly_[0].mod_ = static_cast<int32_t>(500.0f * sr / 11025.0f);
            dly_[0].mod_cur = dly_[0].mod_;

            dly_[1].reconfigure_delay_sec(p.room_size * 0.71f, kMaxReverbDelay, sr, kReverbXfade);
            dly_[1].mod_ = static_cast<int32_t>(700.0f * sr / 11025.0f);
            dly_[1].mod_cur = dly_[1].mod_;
        } else {
            dly_[0].free();
            dly_[1].free();
        }
    }

    // hw.dll.c:447999-448002 re-reads these two every call, changed or not. rvblp lands in the lp field at
    // dly_t+4, so like dlylp it switches at 1.0 and not at 0.
    const float feedback = std::floor(255.0f * p.room_refl) / 256.0f;
    dly_[0].delay_feedback = dly_[1].delay_feedback = feedback;
    dly_[0].lp = dly_[1].lp = static_cast<int>(p.room_rvblp) != 0;
}

float Reverb::do_reverb_one(DelayLine& dly, float vlr, uint32_t& rand_seed) {
    if (!dly.has_buf())
        return 0.0f;

    --dly.mod_cur;
    if (dly.mod_cur < 0)
        dly.mod_cur = dly.mod_;

    const size_t len = dly.buf.size();
    const size_t out_idx = dly.output_ptr;
    float delay = dly.buf[out_idx];

    if (dly.xfade > 0 || std::fabs(delay) > 1e-9f || std::fabs(vlr) > 1e-9f) {
        if (dly.mod_ == 0 && dly.xfade == 0) {
            dly.output_xf = (out_idx + (static_cast<size_t>(rand_u8(rand_seed)) * dly.delay_samples) / 512) % len;
            dly.xfade = kReverbXfade;
        }
        if (dly.xfade > 0) {
            const size_t xf_idx = dly.output_xf;
            const float sample_xf =
                dly.buf[xf_idx] * static_cast<float>(kReverbXfade - dly.xfade) / static_cast<float>(kReverbXfade);
            delay = delay * static_cast<float>(dly.xfade) / static_cast<float>(kReverbXfade) + sample_xf;
            dly.output_xf = (xf_idx + 1) % len;
            --dly.xfade;
            if (dly.xfade == 0)
                dly.output_ptr = dly.output_xf;
        }
        const float val = clip(vlr + dly.delay_feedback * delay);
        float valt = val;
        if (dly.lp) {
            valt = (dly.lp0 + val) * 0.5f;
            dly.lp0 = val;
        }
        dly.buf[dly.input_ptr] = valt;
        dly.advance();
        return valt;
    }

    dly.buf[dly.input_ptr] = 0.0f;
    dly.lp0 = 0.0f;
    dly.advance();
    return 0.0f;
}

void Reverb::process_sample(float& left, float& right, float room_size, uint32_t& rand_seed) {
    if (room_size <= 0.0f)
        return;

    const float vlr = (left + right) * 0.5f;
    float voutm = 0.0f;
    voutm += do_reverb_one(dly_[0], vlr, rand_seed);
    voutm += do_reverb_one(dly_[1], vlr, rand_seed);
    // hw.dll.c:448278, the release engine's wet gain: iVar4 * 0xb >> 6.
    voutm = (11.0f * voutm) / 64.0f;
    left = clip(left + voutm);
    right = clip(right + voutm);
}

} // namespace hldsp
