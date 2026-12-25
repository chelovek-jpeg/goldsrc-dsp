#pragma once

#include <cstdint>
#include <vector>

#include "room_preset.h"

namespace hldsp {

// Half-Life 0.52's room effects, ported from the re-ALPHA decompilation, engine/snd_mix.c:418-1372.
// Where the release chain in RoomDspState is float, this one is the 16 bit mixer it grew out of: every
// delay line holds short samples, every stage sums into an int that is clipped back to the short range,
// and the filters, the wet gain and the crossfades are the engine's own truncating integer arithmetic.
// The decompilation keeps Alpha's bugs on purpose, and they are part of the sound, so they are kept here
// too: the reverb's re-pick trigger reads pdly->mod, the period, rather than the countdown (:1036); the
// amplitude modulation re-picks its targets only where the integer period scaling leaves it at zero, that
// is below SX_BASE_SPEED (:1234); and the left channel's delay replaces the channel instead of adding to
// it (:755).
//
// Three of the engine's slips are not kept, because none of them is a sound. Its `if (position < 0)
// position += cdelaysamplesmax` cannot bring a long line's draw back into the buffer (:1040), so the read
// runs outside the allocation, and it never writes delaysamples back on a crossfade (:960-971), so a length
// change is skipped whenever it matches the length the line was armed with rather than the one it plays -
// see wrap_line in alpha_stages.cpp and the length each check function writes back in alpha_room.cpp. The
// third is the order the reverb's period is written in: SXDLY_Init zeroes it after the caller set it (:601
// against :942), so a line armed from nothing re-picks its read position every crossfade forever. The game
// only reaches that when a freed line is armed again, since SX_Init holds the buffer already, while this
// chain is rebuilt on an engine switch and on a project load - so check_reverb sets the period after the
// arm call, the way the stereo line's caller does (:684).
class AlphaRoomState {
public:
    explicit AlphaRoomState(float sample_rate);

    // SX_RoomProcess's three Check routines plus RoomFX's two flags. The engine re-arms a line only when
    // the room_* value it is built from has moved, so a row is read here and nowhere else.
    void apply_preset(const RoomPreset& p);

    // One frame of the mixer's stream through SX_RoomFX, SXRVB_DoReverb, SXDLY_DoDelay and
    // SXDLY_DoStereoDelay, in that order.
    void process_sample_pair(float& left, float& right);

private:
    // rgsxdly indices, snd_mix.c:432-435. The two reverb lines are kReverb and kReverb + 1.
    enum LineIndex {
        kMonoDelay = 0,
        kReverb = 1,
        kStereoDelay = 3,
    };

    // The engine's SX_* constants, snd_mix.c:430-457.
    static constexpr float kMaxMonoDelay = 0.4f;    // SXDLY_MAX
    static constexpr float kMaxReverbDelay = 0.1f;  // SXRVB_MAX
    static constexpr float kMaxStereoDelay = 0.1f;  // SXSTE_MAX
    static constexpr int kStereoXfadeBits = 7;      // SXSTE_XFADEBITS
    static constexpr int kStereoXfade = 1 << kStereoXfadeBits;
    static constexpr int kReverbXfadeBits = 5;      // SXRVB_XFADEBITS
    static constexpr int kReverbXfade = 1 << kReverbXfadeBits;
    static constexpr int kBaseSpeed = 11025;        // SX_BASE_SPEED
    static constexpr int kAmodPeriodLeft = 350;     // SXAMOD_PERIOD_LEFT
    static constexpr int kAmodPeriodRight = 450;
    static constexpr int kAmodMin = 32;             // SXAMOD_MIN
    static constexpr int kReverbModPeriod1 = 500;   // SXRVB_MOD_PERIOD1
    static constexpr int kReverbModPeriod2 = 700;
    static constexpr float kReverbLine2Scale = 0.71f;  // SXRVB_LINE2_SCALE
    static constexpr int kStereoModPeriod = 5000;      // SXSTE_MOD_PERIOD
    static constexpr int kRandMax = 32767;             // the RAND_MAX the engine divides its draws by

    // dly_t, snd_mix.c:459-480. buf is the GlobalAlloc'ed delay line, and an empty one is the engine's
    // NULL lpdelayline: that is how a line is switched off.
    struct Line {
        int max_samples = 0;
        int lp = 0;
        int input = 0;
        int output = 0;
        int output_xf = 0;
        int xfade = 0;
        int delay_samples = 0;
        int feed = 0;
        int lp0 = 0;
        int lp1 = 0;
        int lp2 = 0;
        int mod = 0;
        int mod_cur = 0;
        std::vector<int16_t> buf;

        bool active() const { return !buf.empty(); }
    };

    // CLIP16, snd_mix.c:29.
    static int clip16(int v) { return v > 32767 ? 32767 : (v < -32768 ? -32768 : v); }

    // rand() on the chain's own seed, and the crossfade offset the two modulating lines build from it.
    static int rand_15(uint32_t& seed);
    static int random_output(uint32_t& seed, int delay_samples);

    void init_line(int index, float max_delay);
    void free_line(int index);
    void check_reverb(const RoomPreset& p);
    void check_delay(const RoomPreset& p);
    void check_stereo(const RoomPreset& p);

    void room_fx(int& left, int& right);
    int reverb_line(Line& dly, int vlr, int left, int right);
    void do_reverb(int& left, int& right);
    void do_delay(int& left, int& right);
    void do_stereo_delay(int& left);

    Line lines_[4];
    int lph_[10] = {};        // rgsxlp: the lowpass history, five left taps then five right taps
    int amod_left_ = 255;     // sxamod_left: a 0-255 gain and the target it slews one step at a time
    int amod_target_left_ = 255;
    int amod_right_ = 255;
    int amod_target_right_ = 255;
    int mod_period_left_ = 0;  // sxmod_period_left, in samples at the chain's grid
    int mod_period_right_ = 0;
    int mod_count_left_ = 0;   // sxmod_count_left
    int mod_count_right_ = 0;
    bool lp_on_ = false;       // flp and fmod, taken once per painted block like the engine does
    bool mod_on_ = false;
    // False for row 0, where the engine enters SX_RoomProcess but every stage is switched off. The
    // processor's contract is that row 0 passes the input through, so the frame is not even rounded
    // through the engine's 16 bit domain in that case.
    bool armed_ = false;
    int speed_;                // shm->speed: the grid the room's lengths and periods count on
    // The engine's *_prev cvar mirrors: a line re-arms only when its own value moved. Starting them
    // below any real value is SX_Init's own choice (snd_mix.c:513-516), so the first row arms all three.
    float delay_prev_ = -1.0f;
    float size_prev_ = -1.0f;
    float stereo_prev_ = -1.0f;
    uint32_t rand_seed_ = 12345;
};

} // namespace hldsp
