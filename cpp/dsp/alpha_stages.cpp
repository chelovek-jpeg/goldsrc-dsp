#include "alpha_room.h"

#include <algorithm>

namespace hldsp {

namespace {

// The modulo the engine's single `+= cdelaysamplesmax` was reaching for (snd_mix.c:1040). It holds only
// while a whole draw stays inside one buffer, and the reverb's draw does not: the offset it adds is
// between one and one and a half lengths, so a length past two thirds of the line is enough to overshoot.
// At the Alpha grid a room_size of 0.09 is a length of 992 against a line of 1103, and the worst draw
// lands on -1487: one addition leaves it at -384, and the line then reads whatever sits in front of its
// own allocation until the counter climbs back through zero. That value is what the feedback loop mixes
// and writes, so the tail never decays. Below two thirds the two forms agree, so the rows that already
// behaved keep every sample they produced.
int wrap_line(int index, int max_samples) {
    const int wrapped = index % max_samples;
    return wrapped < 0 ? wrapped + max_samples : wrapped;
}

} // namespace

// MSVC's rand(), 0..32767. Only the range shapes the sound here, so the draw comes from the same linear
// congruential generator the release chain uses, narrowed to 15 bits instead of 8.
int AlphaRoomState::rand_15(uint32_t& seed) {
    seed = seed * 1103515245u + 12345u;
    return static_cast<int>((seed >> 16) & 0x7fffu);
}

// The offset a line crossfades to: input + delaysamples * rand() / (-2 * RAND_MAX) - delaysamples. The
// division by a negative is a whole number of samples in [-length / 2, 0], taken off the length again.
int AlphaRoomState::random_output(uint32_t& seed, int delay_samples) {
    return delay_samples * rand_15(seed) / (-2 * kRandMax) - delay_samples;
}

void AlphaRoomState::process_sample_pair(float& left, float& right) {
    if (!armed_)
        return;

    // The room runs on 16 bit integers, so the frame is handed over in the mixer's own scale and back
    // out of it. Everything inside the engine narrows by truncation, so this does too.
    int l = clip16(static_cast<int>(left * 32768.0f));
    int r = clip16(static_cast<int>(right * 32768.0f));

    room_fx(l, r);
    do_reverb(l, r);
    do_delay(l, r);
    do_stereo_delay(l);

    left = static_cast<float>(l) / 32768.0f;
    right = static_cast<float>(r) / 32768.0f;
}

// SX_RoomFX, snd_mix.c:1184-1264: a six tap average of the sample history over the whole mix, then the
// amplitude modulation. The sums are integer divisions, which round toward zero.
void AlphaRoomState::room_fx(int& left, int& right) {
    if (!lp_on_ && !mod_on_)
        return;

    int vl = left;
    int vr = right;

    if (lp_on_) {
        // The fresh left sample is written to index 3, which the next sum counts again, and index 4 in
        // the left sum belongs to the right hand history: the cross-channel leak is the reference sound
        // (snd_mix.c:1217-1225 shifts nine times and then writes the two inputs into the middle).
        vl = (vl + lph_[0] + lph_[4] + lph_[3] + lph_[2] + lph_[1]) / 4;

        const int vrsum = lph_[8] + lph_[7] + lph_[6] + lph_[5] + lph_[9];
        lph_[9] = right;
        vr = (vrsum + right) / 4;

        lph_[0] = lph_[1];
        lph_[1] = lph_[2];
        lph_[2] = lph_[3];
        lph_[3] = left;
        lph_[4] = lph_[5];
        lph_[5] = lph_[6];
        lph_[6] = lph_[7];
        lph_[7] = lph_[8];
        lph_[8] = right;
    }

    if (mod_on_) {
        // The two periods are 350 and 450 times the grid's whole multiple of 11025 (snd_mix.c:524-527), so
        // the target branch below only runs on a grid under that base, where the integer division leaves
        // the period at zero. The countdown itself is kept as written either way.
        if (--mod_count_left_ < 0)
            mod_count_left_ = mod_period_left_;
        if (!mod_period_left_)
            amod_target_left_ = std::min(255, 255 * rand_15(rand_seed_) / kRandMax + kAmodMin);
        if (--mod_count_right_ < 0)
            mod_count_right_ = mod_period_right_;
        if (!mod_period_right_)
            amod_target_right_ = std::min(255, 255 * rand_15(rand_seed_) / kRandMax + kAmodMin);

        vl = (amod_left_ * vl) >> 8;
        vr = (amod_right_ * vr) >> 8;

        if (amod_target_left_ > amod_left_)
            amod_left_++;
        else if (amod_target_left_ < amod_left_)
            amod_left_--;

        if (amod_target_right_ > amod_right_)
            amod_right_++;
        else if (amod_target_right_ < amod_right_)
            amod_right_--;
    }

    left = clip16(vl);
    right = clip16(vr);
}

// One reverb delay line, the body SXRVB_DoReverb writes out twice (snd_mix.c:1018-1088 and :1090-1163).
// Returns what the line now holds, after its own lowpass.
int AlphaRoomState::reverb_line(Line& dly, int vlr, int left, int right) {
    if (--dly.mod_cur < 0)
        dly.mod_cur = dly.mod;

    int sampled = dly.buf[dly.output];
    int valt = 0;

    if (dly.xfade != 0 || sampled != 0 || left != 0 || right != 0) {
        // :1036 tests pdly->mod, the period, where the stereo delay tests its countdown, and the period is
        // also what SXDLY_Init zeroes (snd_mix.c:601). check_reverb writes it after that call rather than
        // before it as SXRVB_CheckNewReverbVal does (:942, :950), so an armed line keeps its 500 or 700 and
        // never re-picks, the way a line whose size merely moved already did. The branch still runs on a
        // grid where the period's integer scaling leaves it at zero: the native item on a host slower than
        // SX_BASE_SPEED.
        if (dly.xfade == 0 && dly.mod == 0) {
            dly.output_xf =
                wrap_line(dly.input + random_output(rand_seed_, dly.delay_samples), dly.max_samples);
            dly.xfade = kReverbXfade;
        }

        if (dly.xfade != 0) {
            const int sample_xf = dly.buf[dly.output_xf++];
            sampled = static_cast<int16_t>((((kReverbXfade - dly.xfade) * sample_xf) >> kReverbXfadeBits) +
                                           ((dly.xfade * sampled) >> kReverbXfadeBits));

            if (dly.output_xf >= dly.max_samples)
                dly.output_xf = 0;

            if (!--dly.xfade)
                dly.output = dly.output_xf;
        }

        // The feedback is only added when the line holds something, so a silent line passes the input on
        // without the truncating shift.
        int val = vlr;
        if (sampled != 0)
            val = clip16(vlr + ((dly.feed * sampled) >> 8));

        if (dly.lp != 0) {
            valt = (val + dly.lp0) >> 1;
            dly.lp0 = val;
        } else {
            valt = val;
        }

        dly.buf[dly.input] = static_cast<int16_t>(valt);
    } else {
        dly.lp0 = 0;
        dly.buf[dly.input] = 0;
    }

    if (++dly.input >= dly.max_samples)
        dly.input = 0;

    if (++dly.output >= dly.max_samples)
        dly.output = 0;

    return valt;
}

// SXRVB_DoReverb, snd_mix.c:993-1175. Both lines are fed the same mono sum and their outputs are added
// before one integer /6 puts them back into the two channels.
void AlphaRoomState::do_reverb(int& left, int& right) {
    if (!lines_[kReverb].active())
        return;

    const int vlr = (right + left) >> 1;

    int voutm = reverb_line(lines_[kReverb], vlr, left, right);
    if (lines_[kReverb + 1].active())
        voutm += reverb_line(lines_[kReverb + 1], vlr, left, right);

    left = clip16(voutm / 6 + left);
    right = clip16(voutm / 6 + right);
}

// SXDLY_DoDelay, snd_mix.c:832-900: feedback around the line, the mono sum written in, and a quarter of
// the filtered result mixed back into both channels.
void AlphaRoomState::do_delay(int& left, int& right) {
    Line& d = lines_[kMonoDelay];
    if (!d.active())
        return;

    const int sampled = d.buf[d.output];

    if (sampled == 0 && left == 0 && right == 0) {
        d.lp1 = 0;
        d.lp0 = 0;
        d.buf[d.input] = 0;
    } else {
        int val = clip16(((d.feed * sampled) >> 8) + ((left + right) >> 1));

        int valt;
        if (d.lp != 0) {
            // A three tap average, and the registers are shifted from the *filtered* value's own
            // history (snd_mix.c:871-875), which is not the release engine's [1, 2, 1] / 4.
            valt = (d.lp0 + d.lp1 + val) / 3;
            d.lp0 = d.lp1;
            d.lp1 = val;
        } else {
            valt = val;
        }

        d.buf[d.input] = static_cast<int16_t>(valt);

        left = clip16((valt >> 2) + left);
        right = clip16((valt >> 2) + right);
    }

    if (++d.input >= d.max_samples)
        d.input = 0;

    if (++d.output >= d.max_samples)
        d.output = 0;
}

// SXDLY_DoStereoDelay, snd_mix.c:699-766: the left channel's own line, which hands the channel over to
// the delayed sample rather than mixing it in. Every mod period the read position jumps to a random
// offset, which is where Alpha's flutter comes from.
void AlphaRoomState::do_stereo_delay(int& left) {
    Line& d = lines_[kStereoDelay];
    if (!d.active())
        return;

    if (--d.mod_cur < 0)
        d.mod_cur = d.mod;

    int sampled = d.buf[d.output];

    if (d.xfade == 0 && sampled == 0 && left == 0) {
        d.buf[d.input] = 0;
    } else {
        if (d.xfade == 0 && d.mod_cur == 0) {
            d.output_xf = wrap_line(d.input + random_output(rand_seed_, d.delay_samples), d.max_samples);
            d.xfade = kStereoXfade;
        }

        if (d.xfade != 0) {
            const int sample_xf = d.buf[d.output_xf++];
            sampled = static_cast<int16_t>(
                (static_cast<int16_t>(((kStereoXfade - d.xfade) * sample_xf) >> kStereoXfadeBits)) +
                ((d.xfade * sampled) >> kStereoXfadeBits));

            if (d.output_xf >= d.max_samples)
                d.output_xf = 0;

            if (!--d.xfade)
                d.output = d.output_xf;
        }

        d.buf[d.input] = static_cast<int16_t>(clip16(left));
        left = sampled;
    }

    if (++d.input >= d.max_samples)
        d.input = 0;

    if (++d.output >= d.max_samples)
        d.output = 0;
}

} // namespace hldsp
