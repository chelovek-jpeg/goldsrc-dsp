#include "room_delay.h"

#include <algorithm>
#include <cmath>

namespace hldsp {

namespace {
constexpr float kMaxMonoDelay = 0.4f;
constexpr float kMaxStereoDelay = 0.1f;
constexpr int32_t kStereoXfade = 128;
} // namespace

MonoDelay::MonoDelay(float sample_rate) : sample_rate_(sample_rate) {}

void MonoDelay::apply_preset(const RoomPreset& p) {
    // DLY_CheckNewDelayVal (hw.dll.c:447786-447815) puts the whole rewrite - memset, new length, reset
    // pointers and filter registers - behind the compare of sxdly_delay against its mirror (:447791), so
    // only a delay turn restarts the echo. Latching anything else drops the line on every room knob.
    if (p.room_delay != delay_prev_) {
        delay_prev_ = p.room_delay;
        if (p.room_delay > 0.0f) {
            dly_.ensure_max_capacity(kMaxMonoDelay, sample_rate_);
            const size_t samples =
                std::min(paint_samples(std::min(p.room_delay, kMaxMonoDelay), sample_rate_),
                         dly_.buf.size() - 1);
            std::fill(dly_.buf.begin(), dly_.buf.end(), 0.0f);
            dly_.delay_samples = samples;
            dly_.input_ptr = 0;
            dly_.output_ptr = dly_.buf.size() - samples;
            dly_.xfade = 0;
            dly_.lp0 = 0.0f;
            dly_.lp1 = 0.0f;
            dly_.lp2 = 0.0f;
        } else {
            dly_.free();
        }
    }

    // hw.dll.c:447817-447818 reads both straight out of their cvars on every call. The lp one lands in the
    // int field at dly_t+4, so the float-to-int assignment truncates: under 1.0 the filter is off, however
    // far above zero. Testing the raw float made every partial position sound like a full one.
    dly_.delay_feedback = std::floor(255.0f * p.room_feedback) / 256.0f;
    dly_.lp = static_cast<int>(p.room_dlylp) != 0;
}

void MonoDelay::process_sample(float& left, float& right) {
    if (!dly_.has_buf())
        return;

    const float vlr = (left + right) * 0.5f;
    const float delay = dly_.buf[dly_.output_ptr];

    if (std::fabs(delay) > 1e-9f || std::fabs(left) > 1e-9f || std::fabs(right) > 1e-9f) {
        float val = clip(vlr + dly_.delay_feedback * delay);
        if (dly_.lp) {
            // DLY_DoDelay (hw.dll.c:448431-448435) shifts the three registers with the *unfiltered* value
            // first and then reads them back, so the loop carries a [1, 2, 1] / 4 average of its own input
            // and what it stores in the line (:448437-448438) is that average, not the raw sum.
            dly_.lp2 = dly_.lp1;
            dly_.lp1 = dly_.lp0;
            dly_.lp0 = val;
            val = (2.0f * dly_.lp0 + dly_.lp1 + dly_.lp2) * 0.25f;
        }
        dly_.buf[dly_.input_ptr] = val;
        const float out = val * 0.25f;
        dly_.advance();
        left = clip(left + out);
        right = clip(right + out);
        return;
    }

    dly_.buf[dly_.input_ptr] = 0.0f;
    dly_.lp0 = 0.0f;
    dly_.lp1 = 0.0f;
    dly_.lp2 = 0.0f;
    dly_.advance();
}

StereoDelay::StereoDelay(float sample_rate) : sample_rate_(sample_rate) {}

void StereoDelay::apply_preset(const RoomPreset& p) {
    if (p.room_left > 0.0f) {
        const float d = std::min(p.room_left, kMaxStereoDelay);
        dly_.ensure_max_capacity(kMaxStereoDelay, sample_rate_);
        dly_.reconfigure_delay_sec(d, kMaxStereoDelay, sample_rate_, kStereoXfade);
    } else {
        dly_.free();
    }
}

void StereoDelay::process_sample(float& left, float& right, float room_left, uint32_t& rand_seed) {
    if (room_left <= 0.0f || !dly_.has_buf())
        return;

    // mod_ stays 0 for this line (apply_preset never sets it), so the crossfade trigger below
    // can never fire; kept as is because it defines the reference output.
    --dly_.mod_cur;
    if (dly_.mod_cur < 0)
        dly_.mod_cur = dly_.mod_;

    const size_t len = dly_.buf.size();
    float delay = dly_.buf[dly_.output_ptr];

    if (std::fabs(delay) > 1e-9f || std::fabs(left) > 1e-9f || dly_.xfade > 0) {
        if (dly_.mod_ > 0 && dly_.xfade == 0 && dly_.mod_cur == 0) {
            dly_.output_xf =
                (dly_.output_ptr + (static_cast<size_t>(rand_u8(rand_seed)) * dly_.delay_samples) / 512) % len;
            dly_.xfade = kStereoXfade;
        }
        if (dly_.xfade > 0) {
            const size_t xf_idx = dly_.output_xf;
            const float sample_xf = dly_.buf[xf_idx] * static_cast<float>(kStereoXfade - dly_.xfade) /
                                    static_cast<float>(kStereoXfade);
            delay = delay * static_cast<float>(dly_.xfade) / static_cast<float>(kStereoXfade) + sample_xf;
            dly_.output_xf = (xf_idx + 1) % len;
            --dly_.xfade;
            if (dly_.xfade == 0)
                dly_.output_ptr = dly_.output_xf;
        }
        dly_.buf[dly_.input_ptr] = clip(left);
        dly_.advance();
        left = delay;
        return;
    }

    dly_.buf[dly_.input_ptr] = 0.0f;
    dly_.advance();
}

} // namespace hldsp
