#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hldsp {

// What the engine does to a recording made at the rate the switch selects, and nothing else. A band
// limiter on its own would be a different sound; a filterless pick of a full-band block is a third.
//
// The rule is S_LoadSound's stepscale test (FUN_101ff610, hw.dll.c:447487-447498), which hands the whole
// file once to ResampleSfx (FUN_101ff3f0, hw.dll.c:447278-447374) unless the file already matches the device:
//
//   rate <  shm->speed  lifted up to the mixer rate by the interpolating conversion;
//   rate == shm->speed  left alone - stepscale is pinned to 1.0 (:447490) and the pick copies;
//   rate >  shm->speed  folded down to the mixer rate by the nearest pick.
//
// ResampleSfx sets stepscale = (float)inrate / shm->speed (:447299) where shm->speed is the mixer rate,
// `*(int *)(DAT_10530ca4 + 0x20)` - 11025 painted onto a 22050 DMA grid - before choosing between the two
// primitives this file calls a GridHop:
//
//  - going down it picks the nearest source sample, srcsample = samplefrac >> 8 with
//    fracstep = (int)(stepscale * 256.0f) (:447343, loop :447355-447371). There is no anti-alias filter at
//    all, so everything above the target Nyquist mirrors into the band instead of being removed; that is
//    the character of a 44 kHz recording in this engine, and the fold only ever happens here.
//  - going up it blends the two samples the fractional position falls between,
//    acc = data[(int)j] + (data[(int)j + 1] - data[(int)j]) * (j - (int)j). ResampleSfx itself has no
//    interpolating branch - the loop above repeats a sample while the fraction stays inside it - so this
//    ramp is the mixer's own doubling, which writes the next DMA sample as (a + b) >> 1 exactly between two
//    painted ones (hw.dll.c:448925-448938): a 2:1 lift, and the only lift the room ever sees a source by.
//
// Half-Life 0.52 has one rule instead of three, and it is the same in both directions. ResampleSfx
// (re-ALPHA snd_mem.c:198-251) walks the whole file once at load with stepscale = (float)inrate /
// shm->speed, where shm->speed is SND_SPEED = 11025 (snd_win.c:31), and takes
// srcsample = samplefrac >> 8 with fracstep = (int)(stepscale * 256.0f) - the nearest source sample,
// the pick above, with no interpolating branch to reach. Nothing else converts: the paint functions add
// a cache to the mix with ch->pos += count (snd_mix.c:54,132) and nothing doubles it onto a wider grid,
// so the paintbuffer SX_RoomProcess is handed (snd_mix.c:410) already is a stream of shm->speed samples, which
// makes 11025 both the fold target and the grid the room steps on. kAlphaMixer is that engine,
// kReleaseMixer the one described above.

// Three stages, in the order the signal really goes through them:
//
//  1. GridDown puts the host block on the recording's own grid. This step does band-limit, because
//     the file the emulation stands in for was captured at that rate and physically holds nothing
//     above its Nyquist; picking a full-band block instead would mirror a band that file never had,
//     which is what makes every low-rate item sound like the 44 kHz fold.
//  2. The GridHops above, following the rule the selected mixer gives: the nearest pick onto the mixer
//     rate for a source above it, the 2-point ramp onto it for a source below, and the mixer's own step
//     up to the 22050 DMA grid - or, for Alpha, that first pick alone onto its 11025, in either
//     direction. The room DSP then walks the frames this leaves - SX_RoomProcess is handed the painted
//     count * 2 samples of the doubled stream in the release engine (hw.dll.c:448915,448951) and
//     end - paintedtime samples of the mix in Alpha's (snd_mix.c:410) - so its loops, mods and filters
//     all advance on that mixer's grid and never on the host's.
//  3. GridUp hands the room's mixer-rate stream back at the host rate. In the game this last step is
//     SDL's resampler and not the engine's, so it is clean rather than another ramp.
//
// Every emulated rate goes through all three stages and is clocked by the mixer's grid. The native
// item is the one exception: a recording faster than the mixer has no grid of its own that could be
// rebuilt under the host block, so nothing is thinned, folded or ramped and the room steps on the host
// clock instead. That is what keeps a full-band file's top octave in the output, and its price is that
// the room's own filters then run on a grid twice as fast as the engine's, about -17.7 dB per round
// trip of retained 5.5 kHz against the -71 dB/s the mixer's own grid gives. passthrough() says which of
// the two the item asked for, and the caller must not feed the stages in that case.
//
// Every stage reads its position from an absolute stream index, so the grid - and which input sample
// each output repeats - is the one the engine gets for a whole file, whatever the host block size
// is. The GridHops look ahead, so the frame stream is held back by delay() host samples instead of
// any provisional value being emitted: GridUp's own window, whatever the hops still owe and the
// decimator's half of a kernel, added up. The room between them steps once per frame and owes nothing.

// shm->speed, the rate ResampleSfx divides by (hw.dll.c:447299) and the grid the mixer paints on, which is
// also what the room is clocked by below 22 kHz. In Half-Life 0.52 it is the mixer rate itself, so the fold
// target and the room's clock are the same number.
constexpr double kSound11k = 11025.0;
// The DMA grid the paint is doubled onto, twice shm->speed.
constexpr double kSoundDmaSpeed = 22050.0;
// The mixer paints on the 11025 grid and doubles every painted sample onto the DMA grid by the ramp
// (hw.dll.c:448925-448938), and SX_RoomProcess is then handed the doubled count (:448951), so the room's
// stream moves in pairs. That is why a delay line sizes itself (int)(sec * 11025) * 2
// (hw.dll.c:447801,447842,447901,447973) and never (int)(sec * 22050): a 30 ms delay is 660 grid samples
// for the engine and 661 for that second formula. Alpha has no such step - it mixes at shm->speed directly
// - so its room lengths are (int)(sec * 11025) once over.
constexpr int64_t kPaintSteps = 2;
// Half-width of both sinc kernels in grid samples: 16 grid periods, so the transition band stays a
// fixed fraction of the grid rate whatever the host rate is (the accepted SoX-parity geometry).
constexpr int64_t kGridSpan = 16;

// Which of the two engines the stages below implement. speed is its mixer rate, the grid the stream the
// room is handed steps on; ramp_up says whether it has the interpolating primitive at all, which is
// what turns a lift onto that grid from a pick into a blend.
struct MixerRule
{
    double speed;
    bool ramp_up;
};

constexpr MixerRule kReleaseMixer = { kSoundDmaSpeed, true };
constexpr MixerRule kAlphaMixer = { kSound11k, false };

// Stage 1: the recording's own sample grid, band-limited to it. Kaiser beta 9, rolloff 0.95, 16 grid
// periods of support per side, which is the row set the reference files were made with.
class GridDown {
public:
    void configure(double host_rate, double grid_rate);

    // Append n host samples, emit every frame whose window is complete, keep the rest. Never more
    // than n + 1 frames.
    int push(const float* in_l, const float* in_r, int n, float* out_l, float* out_r);
    void reset();

    // The host samples this stage is late by, and the grid it writes.
    int64_t half() const { return half_; }
    double grid_rate() const { return grid_rate_; }

private:
    bool set_ = false;
    int64_t p_ = 1; // host_rate / gcd
    int64_t q_ = 1; // grid_rate / gcd
    int64_t taps_ = 2 * kGridSpan;
    int64_t half_ = kGridSpan;
    double grid_rate_ = kSoundDmaSpeed;
    std::vector<float> rows_; // q_ rows of taps_
    std::vector<float> in_l_, in_r_;
    int64_t in_base_ = 0; // host sample index of in_l_[0]
    int64_t frames_ = 0;  // frames emitted since the last reset
};

// One conversion between two of those grids, in whichever of the engine's primitives the direction and
// the rule ask for.
class GridHop {
public:
    // ramp_up comes from the MixerRule: the release engine interpolates onto its rate, Alpha's
    // ResampleSfx picks onto it.
    void configure(double in_rate, double out_rate, bool ramp_up);

    // Append n input samples, then emit every output whose inputs - and for a blend the neighbour -
    // have arrived. The rest of the input is kept for the next call; out_l()/out_r() hold the results
    // until the next call.
    void feed(const float* in_l, const float* in_r, int n);

    void reset();

    double in_rate() const { return in_rate_; }
    double out_rate() const { return out_rate_; }
    // Input samples one more output still needs beyond the ones already produced, in this hop's own
    // input samples; the caller converts them with in_rate().
    int64_t owed() const;
    const std::vector<float>& out_l() const { return out_l_; }
    const std::vector<float>& out_r() const { return out_r_; }

private:
    // The value of output index k. -1 when the input it points at has not arrived; 0 for an exact
    // single sample (a pick, or a blend position that lands on one); 1 for a blend; 2 for a blend
    // whose neighbour is still owed, which is the value the engine itself falls back to at the end of
    // a cache - the mixer's ramp reads a neighbour only where it has one to read (hw.dll.c:448931,
    // :448935) - feed() treats it as "not yet".
    int value_at(int64_t k, float* out_l, float* out_r) const;
    // Drops inputs no later output can read, clamped to what has actually been fed.
    void trim(int64_t keep);

    double in_rate_ = kSoundDmaSpeed;
    double out_rate_ = kSoundDmaSpeed;
    double step_ = 1.0;  // input samples per output: the engine's stepscale
    bool blend_ = false; // going up and the rule has the interpolating primitive

    std::vector<float> in_l_;
    std::vector<float> in_r_;
    int64_t in_base_ = 0; // stream index of in_l_[0]
    int64_t produced_ = 0;

    std::vector<float> out_l_;
    std::vector<float> out_r_;
};

// Stage 3: the DMA stream back at the host clock, clean. Same kernel family as GridDown.
class GridUp {
public:
    // hop_hold and thin_half are the host samples the frame producer still owes and the half of the
    // kernel in front of it; both are added to this stage's own window to get the hold-back.
    void configure(double grid_rate, double host_rate, int64_t hop_hold, int64_t thin_half);

    // Append the frames the stages in front produced, then write exactly n host samples.
    void pull(const float* frames_l, const float* frames_r, int frames, float* out_l, float* out_r,
              int n);
    void reset();

    int64_t delay() const { return delay_; }

private:
    bool set_ = false;
    int64_t p_ = 1; // host_rate / gcd
    int64_t q_ = 1; // grid_rate / gcd
    int64_t delay_ = 2 * kGridSpan + 1;
    std::vector<float> rows_; // p_ rows of 2 * kGridSpan + 1
    std::vector<float> in_l_, in_r_;
    int64_t in_base_ = 0; // frame index of in_l_[0]
    int64_t emitted_ = 0; // host samples written since the last reset
};

// The rate switch of the emulation: what the engine whose mixer rule is handed in does to a recording
// made at that rate, up to the stream the room is handed, and what happens to the room's output on the
// way back to the host.
class GameBandLimit {
public:
    // host_rate is the block the plugin is given, source_rate the rate the switch selects: one of the
    // engine's three source rates 44100/22050/11025, or 0 for the native item, which converts nothing and
    // leaves every stage bypassed. mixer decides stage 2 and the grid stage 3 reads back from.
    void configure(double host_rate, double source_rate, const MixerRule& mixer);
    // True for the native item: the caller runs the chain on the host block itself, at the host clock.
    bool passthrough() const { return passthrough_; }

    // Host block to the recording's own grid. Only the frames whose window is complete are emitted;
    // never more than n + 1.
    int push(const float* in_l, const float* in_r, int n, float* out_l, float* out_r);
    // That grid onto the stream SX_RoomProcess is handed (hw.dll.c:448921,448951): the selected rule's
    // fold or lift, then the mixer's own step up to its rate. The room walks the frames this returns,
    // one chain step per frame. Never more than n * 22050 / source_rate + 2.
    int run_hops(const float* in_l, const float* in_r, int n, float* out_l, float* out_r);
    // The room's DMA stream back to exactly n host samples, delay() host samples behind the input.
    void pull(const float* frames_l, const float* frames_r, int frames, float* out_l, float* out_r,
              int n);

    void reset();
    // Whole-path delay in host samples, the same for every block.
    int64_t delay() const { return delay_; }

private:
    bool passthrough_ = true; // the native item: no stage runs at all
    bool thinning_ = false;   // stage 1 runs
    int64_t delay_ = 0;

    GridDown down_;
    std::vector<GridHop> hops_; // stage 2, the engine's own primitives
    GridUp up_;
};

// The source's own depth: the mixer reads 16 bit as int16 / 32768 and 8 bit as (u - 128) / 128, so
// dropping to either grid is what a low-bit recording does on the way in. The dither is triangular
// (TPDF, two uniform halves) with no noise shaping - the shape and the exact 12.5/75/12.5 % his
// files show - scaled by `level`, the program level of the source ahead of the conversions, and
// reaching full weight one target LSB up. Measured ahead of them on purpose: an emulated rate that
// removes all of the program must still be filled with the noise, while level 0 (a silent block)
// returns exact zeros instead of hissing. Callers run this on the sample stream at the rate the
// recording was made at, so the noise fills only the band that rate carries. With `dither` false the
// grid stays and only the draw is dropped, which is what SoX leaves behind with -D. bits 0 leaves the
// samples alone.
void quantize_depth(float* l, float* r, int n, int bits, uint32_t* seed, double level, bool dither);

} // namespace hldsp
