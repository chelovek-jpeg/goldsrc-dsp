#include "alpha_room.h"

#include <algorithm>

namespace hldsp {

AlphaRoomState::AlphaRoomState(float sample_rate) : speed_(static_cast<int>(sample_rate)) {
    // SX_Init, snd_mix.c:506-527: the lines and the filter history come up zeroed, the modulation is
    // fully open at 255, and the two periods are the 11025 counts scaled by the grid's whole multiple
    // of it - which is integer division, so a grid below 11025 leaves both periods at zero.
    mod_period_left_ = kAmodPeriodLeft * (speed_ / kBaseSpeed);
    mod_count_left_ = kAmodPeriodLeft * (speed_ / kBaseSpeed);
    mod_period_right_ = kAmodPeriodRight * (speed_ / kBaseSpeed);
    mod_count_right_ = kAmodPeriodRight * (speed_ / kBaseSpeed);
}

// SXDLY_Init, snd_mix.c:551-609. Note that every request is clamped at SXDLY_MAX, the mono delay's own
// maximum, so the shorter maxima of the reverb and the stereo line are only ever reached through it.
// The length the line starts reading back at is the previous delaysamples, which the caller has just
// written for a freshly armed line and leaves alone otherwise.
void AlphaRoomState::init_line(int index, float max_delay) {
    Line& d = lines_[index];
    free_line(index);

    const float delay = max_delay > kMaxMonoDelay ? kMaxMonoDelay : max_delay;
    if (delay == 0.0f)
        return;

    d.max_samples = static_cast<int>(static_cast<float>(speed_) * delay + 1.0f);
    d.buf.assign(static_cast<size_t>(d.max_samples), 0);
    d.input = 0;
    d.output = d.max_samples - d.delay_samples;
    d.xfade = 0;
    d.mod = 0;
    d.lp = 1;
    d.mod_cur = 0;
    d.lp0 = 0;
    d.lp1 = 0;
    d.lp2 = 0;
}

void AlphaRoomState::free_line(int index) { lines_[index].buf.clear(); }

// SXDLY_CheckNewDelayVal, snd_mix.c:775-823. A changed room_delay rewrites the whole line instead of
// crossfading it, so the old echo is dropped along with the filter's registers.
void AlphaRoomState::check_delay(const RoomPreset& p) {
    Line& d = lines_[kMonoDelay];

    if (p.room_delay != delay_prev_) {
        const float value = p.room_delay;
        if (value == 0.0f) {
            free_line(kMonoDelay);
            delay_prev_ = value;
        } else {
            if (!d.active())
                init_line(kMonoDelay, kMaxMonoDelay);

            const float clamped = value >= kMaxMonoDelay ? kMaxMonoDelay : value;
            d.delay_samples = static_cast<int>(static_cast<double>(speed_) * clamped);
            std::fill(d.buf.begin(), d.buf.end(), static_cast<int16_t>(0));
            d.lp0 = 0;
            d.lp1 = 0;
            d.lp2 = 0;
            d.input = 0;
            d.output = d.max_samples - d.delay_samples;
            delay_prev_ = value;

            if (!d.delay_samples)
                free_line(kMonoDelay);
        }
    }

    // These two are re-read on every call, changed value or not: room_dlylp is used as a flag straight
    // out of the float, so the release table's 2.0 counts as on just like 1.0 would.
    d.lp = static_cast<int>(p.room_dlylp);
    d.feed = static_cast<int>(p.room_feedback * 255.0f);
}

// SXRVB_CheckNewReverbVal, snd_mix.c:909-984. room_size arms both lines, the second one shorter by
// SXRVB_LINE2_SCALE, and each gets its own crossfade period.
void AlphaRoomState::check_reverb(const RoomPreset& p) {
    if (p.room_size != size_prev_) {
        size_prev_ = p.room_size;

        if (p.room_size == 0.0f) {
            free_line(kReverb);
            free_line(kReverb + 1);
        } else {
            for (int i = kReverb; i <= kReverb + 1; i++) {
                Line& d = lines_[i];
                float delay = i == kReverb ? p.room_size : p.room_size * kReverbLine2Scale;
                if (delay >= kMaxReverbDelay)
                    delay = kMaxReverbDelay;

                const int delay_samples = static_cast<int>(delay * static_cast<double>(speed_));

                if (!d.active()) {
                    d.delay_samples = delay_samples;
                    init_line(i, kMaxReverbDelay);
                }

                // The period goes down after the arm call, where SXDLY_CheckNewStereoDelayVal puts its own
                // (snd_mix.c:684), rather than before it as SXRVB_CheckNewReverbVal does (:942, :950).
                // SXDLY_Init ends by zeroing it (:601), so the engine's order leaves a line armed from
                // nothing at mod == 0, and reverb_line gates its re-pick on that period rather than the
                // countdown (:1036) - the read position then jumps every SXRVB_XFADE forever. The game
                // reaches that only when a freed line is armed again, because SX_Init already holds the
                // buffer; this chain is rebuilt on every engine switch and project load, which makes the
                // rare case the normal one. A surviving period is what a moved size gives an active line
                // already, so an armed line starts on the quiet tail.
                d.mod = (i == kReverb ? kReverbModPeriod1 : kReverbModPeriod2) * (speed_ / kBaseSpeed);
                d.mod_cur = d.mod;

                // prevsamples is read after that, so a line armed for the first time starts at the new
                // length without a crossfade, and a length that rounds to nothing frees it again.
                const int prev_samples = d.delay_samples;
                if (delay_samples != prev_samples) {
                    d.output_xf = d.input - delay_samples;
                    if (d.output_xf < 0)
                        d.output_xf += d.max_samples;
                    d.xfade = kReverbXfade;
                    // The engine writes pdly->delaysamples only on the branch above and leaves the crossfade
                    // branch holding the length the line was first armed at (snd_mix.c:959 against :963-971).
                    // Every later change is measured against that stale number, so a size and the size it was
                    // armed with look equal and the crossfade is skipped: the line goes on playing the length
                    // it last moved to, which is why one preset's room arrives as the previous one's. The
                    // field is also what reverb_line draws its random offsets from, so a stale one moves the
                    // flutter off the length the line actually has.
                    d.delay_samples = delay_samples;
                }

                // Tested against the length just picked rather than the one read beforehand: the two differ
                // only when an active line is being taken down to nothing, and that line would otherwise
                // crossfade to a read position on top of its own write position and spend the whole buffer
                // as one delay, which is the tail that repeats forever instead of decaying.
                if (!delay_samples)
                    free_line(i);
            }
        }
    }

    lines_[kReverb].feed = static_cast<int>(p.room_refl * 255.0f);
    lines_[kReverb].lp = static_cast<int>(p.room_rvblp);
    lines_[kReverb + 1].feed = lines_[kReverb].feed;
    lines_[kReverb + 1].lp = static_cast<int>(p.room_rvblp);
}

// SXDLY_CheckNewStereoDelayVal, snd_mix.c:638-690. Unlike the other two, this one does set the line's
// mod period, which is what lets the stereo delay re-pick its length while it plays.
void AlphaRoomState::check_stereo(const RoomPreset& p) {
    Line& d = lines_[kStereoDelay];

    if (stereo_prev_ == p.room_left)
        return;

    const float value = p.room_left;
    if (value == 0.0f) {
        free_line(kStereoDelay);
        stereo_prev_ = 0.0f;
        return;
    }

    const float delay = value >= kMaxStereoDelay ? kMaxStereoDelay : value;
    const int delay_samples = static_cast<int>(static_cast<double>(speed_) * delay);

    if (!d.active()) {
        d.delay_samples = delay_samples;
        init_line(kStereoDelay, kMaxStereoDelay);
    }

    if (d.delay_samples != delay_samples) {
        d.output_xf = d.input - delay_samples;
        if (d.output_xf < 0)
            d.output_xf += d.max_samples;
        d.xfade = kStereoXfade;
        // The engine's crossfade branch leaves the field at the armed length (snd_mix.c:671-679), which
        // is the same stale field the reverb skips its own crossfade on, and this line's random
        // re-pick draws its offset from it.
        d.delay_samples = delay_samples;
    }

    stereo_prev_ = value;
    d.mod = kStereoModPeriod * (speed_ / kBaseSpeed);
    d.mod_cur = d.mod;

    if (!d.delay_samples)
        free_line(kStereoDelay);
}

void AlphaRoomState::apply_preset(const RoomPreset& p) {
    // SX_RoomProcess arms reverb, then the mono delay, then the stereo delay (snd_mix.c:1353-1355), and
    // reads RoomFX's flags from the cvars each time it is called.
    check_reverb(p);
    check_delay(p);
    check_stereo(p);

    lp_on_ = p.room_lp != 0.0f;
    mod_on_ = p.room_mod != 0.0f;
    armed_ = lp_on_ || mod_on_ || lines_[kReverb].active() || lines_[kMonoDelay].active() ||
             lines_[kStereoDelay].active();
}

} // namespace hldsp
