#include "resampler.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace hldsp {
namespace {

// SoX's default window for the -r resampler: beta 9 gives about -90 dB of sidelobe, and the passband
// edge sits at 95 % of the target Nyquist, which is what the two reference files hold.
constexpr double kBeta = 9.0;
constexpr double kRolloff = 0.95;
constexpr double kPi = 3.14159265358979323846;

double bessel_i0(double x) {
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k <= 40; k++) {
        term *= (x * x) / (4.0 * static_cast<double>(k) * k);
        sum += term;
    }
    return sum;
}

double sinc_pi(double x) {
    if (x == 0.0)
        return 1.0;
    const double px = kPi * x;
    return std::sin(px) / px;
}

// One phase row of the lowpass: `taps` samples read at `fc` cycles per input sample, with the grid
// shifted by `shift` of an input sample, normalized to unit sum so the stage has unity gain.
void fill_row(float* row, double* scratch, int64_t taps, double fc, double shift, double i0_beta) {
    const double a0 = 2.0 / static_cast<double>(taps);
    // Integer halving: an even row is centered between its two middle taps, an odd one on its
    // middle tap, which is the grid the offline reference measures.
    const double half = static_cast<double>(taps / 2);
    double sum = 0.0;
    for (int64_t m = 0; m < taps; m++) {
        const double t = static_cast<double>(m) - half - shift;
        const double a = a0 * std::fabs(t);
        const double w = a >= 1.0 ? 0.0 : bessel_i0(kBeta * std::sqrt(1.0 - a * a)) / i0_beta;
        const double v = sinc_pi(2.0 * fc * t) * w;
        scratch[m] = v;
        sum += v;
    }
    for (int64_t m = 0; m < taps; m++)
        row[m] = static_cast<float>(scratch[m] / sum);
}

// Sum over the taps whose input still exists. Samples before the start of the stream contribute
// nothing, which is what the offline reference does too, and it only ever happens for the first
// frames of a fresh pipeline: the hold-back leaves enough slack for every later block.
float tap_dot(const float* row, int64_t taps, const std::vector<float>& buf, int64_t base,
              int64_t first) {
    int64_t lo = base - first;
    if (lo < 0)
        lo = 0;
    int64_t hi = static_cast<int64_t>(buf.size()) + base - first;
    if (hi > taps)
        hi = taps;
    float acc = 0.0f;
    for (int64_t m = lo; m < hi; m++)
        acc += row[m] * buf[static_cast<size_t>(first + m - base)];
    return acc;
}

// The ratio of two rates, reduced, the way both sinc stages index their phase rows.
void reduce_ratio(double in_rate, double out_rate, int64_t* p, int64_t* q)
{
    int64_t a = static_cast<int64_t>(in_rate + 0.5);
    int64_t b = static_cast<int64_t>(out_rate + 0.5);
    if (a <= 0 || b <= 0) {
        *p = *q = 1;
        return;
    }
    const int64_t common = std::gcd(a, b);
    *p = a / common;
    *q = b / common;
}

uint32_t lcg_next(uint32_t* seed) {
    *seed = *seed * 1664525u + 1013904223u;
    return *seed;
}

} // namespace

void GridHop::configure(double in_rate, double out_rate, bool ramp_up)
{
    in_rate_ = in_rate;
    out_rate_ = out_rate;
    // ResampleSfx: stepscale = (float)inrate / shm->speed (hw.dll.c:447299), and this is that ratio read
    // the same way in both directions.
    step_ = in_rate / out_rate;
    // Going up is the 2-point ramp, going down the nearest pick; equal rates is the engine's
    // stepscale 1 case, which copies (hw.dll.c:447321) and is filtered out by the caller instead.
    // Alpha's rule has no ramp to reach, so its lift onto shm->speed is the same pick its fold is
    // (snd_mem.c:235-249).
    blend_ = ramp_up && out_rate > in_rate;
    reset();
}

void GridHop::reset()
{
    in_l_.clear();
    in_r_.clear();
    in_base_ = 0;
    produced_ = 0;
    out_l_.clear();
    out_r_.clear();
}

int GridHop::value_at(int64_t k, float* out_l, float* out_r) const
{
    const int64_t count = static_cast<int64_t>(in_l_.size());
    const double pos = step_ * static_cast<double>(k);
    const int64_t here = static_cast<int64_t>(pos); // (int)j, which is a truncation and k is >= 0
    if (here < in_base_ || here - in_base_ >= count)
        return -1; // its input sample is still owed

    const int64_t at = here - in_base_;
    const double frac = pos - static_cast<double>(here);
    if (!blend_ || frac == 0.0)
    {
        // ResampleSfx: srcsample = samplefrac >> 8 with samplefrac += (int)(stepscale * 256.0f)
        // (hw.dll.c:447343, loop :447355-447371). The index repeats while j stays inside one integer,
        // which is the mirror-producing pick the engine makes; nothing is averaged or filtered first.
        *out_l = in_l_[at];
        *out_r = in_r_[at];
        return 0;
    }
    if (at + 1 >= count)
    {
        // The ramp wants data[(int)j + 1]. The mixer's doubling only reads that neighbour where the
        // painted stream still holds one (hw.dll.c:448931, :448935); a held-back value here would have
        // to be corrected later, so feed() treats 2 as "not yet".
        *out_l = in_l_[at];
        *out_r = in_r_[at];
        return 2;
    }
    // acc = data[j] + (data[j + 1] - data[j]) * (j - (int)j), the same ramp the mixer's doubling writes
    // as (a + b) >> 1 exactly between two painted samples (hw.dll.c:448925-448938).
    *out_l = static_cast<float>(in_l_[at] + (static_cast<double>(in_l_[at + 1]) - in_l_[at]) * frac);
    *out_r = static_cast<float>(in_r_[at] + (static_cast<double>(in_r_[at + 1]) - in_r_[at]) * frac);
    return 1;
}

void GridHop::feed(const float* in_l, const float* in_r, int n)
{
    in_l_.insert(in_l_.end(), in_l, in_l + n);
    in_r_.insert(in_r_.end(), in_r, in_r + n);
    out_l_.clear();
    out_r_.clear();

    // Greedy, and only exact values: an output leaves once every sample it reads is on the grid, so
    // nothing here is provisional and no later block has to correct an earlier one.
    while (true)
    {
        float l = 0.0f;
        float r = 0.0f;
        const int got = value_at(produced_, &l, &r);
        if (got < 0 || got == 2)
            break;
        out_l_.push_back(l);
        out_r_.push_back(r);
        produced_++;
    }
    trim(static_cast<int64_t>(step_ * static_cast<double>(produced_)));
}

int64_t GridHop::owed() const
{
    // A pick reads output k at input sample floor(step * k), so one output can be up to ceil(step)
    // inputs ahead of the outputs already produced; a ramp needs its neighbour, one more.
    const int64_t span = static_cast<int64_t>(std::ceil(step_));
    return blend_ ? span + 1 : span;
}

void GridHop::trim(int64_t keep)
{
    // No later output can read below `keep`, but that position has generally not been fed yet, and
    // in_base_ may not run ahead of the samples actually given: the next block dates its first input
    // from it. So the trim stops at the end of the buffer.
    const int64_t limit = in_base_ + static_cast<int64_t>(in_l_.size());
    keep = std::min(keep, limit);
    if (keep > in_base_)
    {
        const size_t drop = static_cast<size_t>(keep - in_base_);
        in_l_.erase(in_l_.begin(), in_l_.begin() + static_cast<ptrdiff_t>(drop));
        in_r_.erase(in_r_.begin(), in_r_.begin() + static_cast<ptrdiff_t>(drop));
        in_base_ = keep;
    }
}

void GridDown::configure(double host_rate, double grid_rate)
{
    reset();
    set_ = false;
    grid_rate_ = grid_rate;
    if (!(grid_rate > 0.0 && grid_rate < host_rate))
        return; // a grid the host already sits on needs no band limit

    int64_t p = 1;
    int64_t q = 1;
    reduce_ratio(host_rate, grid_rate, &p, &q);
    p_ = p;
    q_ = q;
    // kGridSpan grid periods of support, measured in the host samples this stage reads.
    taps_ = 2 * ((kGridSpan * p + q - 1) / q);
    half_ = taps_ / 2;

    const double i0_beta = bessel_i0(kBeta);
    std::vector<double> scratch(static_cast<size_t>(taps_));
    const double fc = kRolloff * static_cast<double>(q) / (2.0 * static_cast<double>(p));
    rows_.assign(static_cast<size_t>(q * taps_), 0.0f);
    for (int64_t ph = 0; ph < q; ph++)
        fill_row(rows_.data() + static_cast<size_t>(ph * taps_), scratch.data(), taps_, fc,
                 static_cast<double>(ph) / static_cast<double>(q), i0_beta);
    set_ = true;
}

void GridDown::reset()
{
    in_l_.clear();
    in_r_.clear();
    in_base_ = 0;
    frames_ = 0;
}

int GridDown::push(const float* in_l, const float* in_r, int n, float* out_l, float* out_r)
{
    if (!set_)
        return 0;
    in_l_.insert(in_l_.end(), in_l, in_l + n);
    in_r_.insert(in_r_.end(), in_r, in_r + n);
    const int64_t last = in_base_ + static_cast<int64_t>(in_l_.size()) - 1;

    int produced = 0;
    while (true)
    {
        // Frame k sits at host index frames * P / Q and reads taps around it, so its window has to
        // be on the grid before the frame can leave.
        const int64_t base = (frames_ * p_) / q_;
        if (base + half_ - 1 > last)
            break; // its window is not fed yet; the tail of the input is still usable next block
        const float* row = rows_.data() + static_cast<size_t>((frames_ * p_) % q_) * taps_;
        out_l[produced] = tap_dot(row, taps_, in_l_, in_base_, base - half_);
        out_r[produced] = tap_dot(row, taps_, in_r_, in_base_, base - half_);
        produced++;
        frames_++;
    }

    const int64_t keep = (frames_ * p_) / q_ - half_;
    if (keep > in_base_)
    {
        const size_t drop = static_cast<size_t>(keep - in_base_);
        in_l_.erase(in_l_.begin(), in_l_.begin() + static_cast<ptrdiff_t>(drop));
        in_r_.erase(in_r_.begin(), in_r_.begin() + static_cast<ptrdiff_t>(drop));
        in_base_ = keep;
    }
    return produced;
}

void GridUp::configure(double grid_rate, double host_rate, int64_t hop_hold, int64_t thin_half)
{
    reset();
    set_ = false;
    if (!(grid_rate > 0.0 && host_rate > 0.0))
        return;

    int64_t p = 1;
    int64_t q = 1;
    reduce_ratio(host_rate, grid_rate, &p, &q);
    p_ = p;
    q_ = q;

    const int64_t taps = 2 * kGridSpan + 1;
    if (grid_rate == host_rate)
    {
        // The DMA stream already is the host clock, so nothing is interpolated here; the one-tap row
        // keeps the absolute indexing and the hold-back of the stages in front.
        delay_ = hop_hold + thin_half;
        rows_.assign(1, 1.0f);
        set_ = true;
        return;
    }

    // This stage's own window, plus whatever the stages in front of it still owe.
    delay_ = ((kGridSpan + 1) * p + q - 1) / q + hop_hold + thin_half;

    const double i0_beta = bessel_i0(kBeta);
    std::vector<double> scratch(static_cast<size_t>(taps));
    const double fc = kRolloff / 2.0;
    rows_.assign(static_cast<size_t>(p * taps), 0.0f);
    for (int64_t ph = 0; ph < p; ph++)
        fill_row(rows_.data() + static_cast<size_t>(ph * taps), scratch.data(), taps, fc,
                 static_cast<double>(ph) / static_cast<double>(p), i0_beta);
    set_ = true;
}

void GridUp::reset()
{
    in_l_.clear();
    in_r_.clear();
    in_base_ = 0;
    emitted_ = 0;
}

void GridUp::pull(const float* frames_l, const float* frames_r, int frames, float* out_l,
                  float* out_r, int n)
{
    if (!set_)
        return;
    in_l_.insert(in_l_.end(), frames_l, frames_l + frames);
    in_r_.insert(in_r_.end(), frames_r, frames_r + frames);
    const int64_t taps = static_cast<int64_t>(rows_.size()) / p_;
    const int64_t half = taps / 2;

    for (int i = 0; i < n; i++, emitted_++)
    {
        out_l[i] = 0.0f;
        out_r[i] = 0.0f;
        const int64_t jj = emitted_ - delay_;
        if (jj < 0)
            continue; // the pipeline has not reached the first grid frame yet
        const int64_t base = (jj * q_) / p_;
        const float* row = rows_.data() + static_cast<size_t>((jj * q_) % p_) * taps;
        out_l[i] = tap_dot(row, taps, in_l_, in_base_, base - half);
        out_r[i] = tap_dot(row, taps, in_r_, in_base_, base - half);
    }

    if (emitted_ < delay_)
        return;
    // Stops at the end of what was actually appended, so in_base_ never dates the next block's first
    // frame ahead of the frames that exist.
    const int64_t limit = in_base_ + static_cast<int64_t>(in_l_.size());
    const int64_t keep = std::min(((emitted_ - delay_) * q_) / p_ - half, limit);
    if (keep > in_base_)
    {
        const size_t drop = static_cast<size_t>(keep - in_base_);
        in_l_.erase(in_l_.begin(), in_l_.begin() + static_cast<ptrdiff_t>(drop));
        in_r_.erase(in_r_.begin(), in_r_.begin() + static_cast<ptrdiff_t>(drop));
        in_base_ = keep;
    }
}

void GameBandLimit::configure(double host_rate, double source_rate, const MixerRule& mixer)
{
    reset();
    // The native item is the exception this switch exists for: the recording keeps the band the host
    // gave it, so no stage runs and the caller clocks the room on the host block itself. Putting it on
    // the mixer grid here would take back exactly what the item is asked to keep.
    if (source_rate <= 0.0)
        return;
    passthrough_ = false;

    double grid = source_rate;
    // A recording faster than the host: those samples never reached us, so there is nothing of that
    // file's own grid to rebuild from what did, and no fold that would not invent a band. The block is
    // carried across as the grid instead.
    if (grid > host_rate)
        grid = host_rate;

    // Stage 1. The host is faster than the recording here, so the block does hold its samples and can
    // be put on that grid.
    thinning_ = grid < host_rate;
    if (thinning_)
        down_.configure(host_rate, grid);

    // Stage 2: the conversions this engine makes of the file, on those frames.
    double cache = mixer.speed;
    if (grid > mixer.speed)
    {
        // ResampleSfx: above the paint rate the file is folded onto shm->speed = 11025 by the nearest pick
        // (hw.dll.c:447299, :447343, loop :447355-447371) with no anti-alias filter in front of it. This is
        // the only place that fold happens, and for Alpha - whose mixer rate is that same 11025 - it is the
        // only conversion there is.
        hops_.emplace_back();
        hops_.back().configure(grid, kSound11k, false);
        cache = kSound11k;
    }
    else if (grid < mixer.speed)
    {
        // Below it the file is lifted to the mixer rate - S_LoadSound converts anything that is not already
        // the device's own rate (hw.dll.c:447487-447498) - by the 2-point ramp where the engine has one and
        // by the same pick where it does not (snd_mem.c:235-249).
        hops_.emplace_back();
        hops_.back().configure(grid, mixer.speed, mixer.ramp_up);
    }
    if (cache < mixer.speed)
    {
        // The mixer steps the cache it holds up to its own rate by the same ramp: the painted stream is
        // doubled onto the DMA grid sample by sample (hw.dll.c:448925-448938).
        hops_.emplace_back();
        hops_.back().configure(cache, mixer.speed, mixer.ramp_up);
    }

    // What the hop chain can still owe when a block leaves it, in host samples: each hop looks ahead
    // by owed() of its own input samples, and those are worth host / in_rate of a host sample each.
    // The room between here and GridUp steps once per frame and adds nothing.
    int64_t hop_hold = 0;
    for (const GridHop& hop : hops_)
        hop_hold += static_cast<int64_t>(std::ceil(hop.owed() * host_rate / hop.in_rate()));

    // Stage 3: that mixer's stream back at the host clock, carrying the look-ahead it depends on.
    up_.configure(mixer.speed, host_rate, hop_hold, thinning_ ? down_.half() : 0);
    delay_ = up_.delay();
}

int GameBandLimit::push(const float* in_l, const float* in_r, int n, float* out_l, float* out_r)
{
    if (!thinning_)
    {
        std::copy_n(in_l, n, out_l);
        std::copy_n(in_r, n, out_r);
        return n; // the block is already on the grid stage 2 reads
    }
    return down_.push(in_l, in_r, n, out_l, out_r);
}

int GameBandLimit::run_hops(const float* in_l, const float* in_r, int n, float* out_l, float* out_r)
{
    const float* l = in_l;
    const float* r = in_r;
    int count = n;
    for (GridHop& hop : hops_)
    {
        hop.feed(l, r, count);
        l = hop.out_l().data();
        r = hop.out_r().data();
        count = static_cast<int>(hop.out_l().size());
    }
    // Copied out rather than handed back by reference: the room rewrites these frames in place, and a
    // grid that already is the mixer rate has no hop whose buffer they could come from.
    std::copy_n(l, count, out_l);
    std::copy_n(r, count, out_r);
    return count;
}

void GameBandLimit::pull(const float* frames_l, const float* frames_r, int frames, float* out_l,
                         float* out_r, int n)
{
    up_.pull(frames_l, frames_r, frames, out_l, out_r, n);
}

void GameBandLimit::reset()
{
    passthrough_ = true;
    thinning_ = false;
    delay_ = 0;
    down_.reset();
    hops_.clear();
    up_.reset();
}

namespace {

// The tie goes away from zero, which is the law both donors use: SoX writes `d1 < 0? d1 - .5 : d1 + .5`
// and the engine's own conversion macro is `(v) >= 0.0 ? (int)((v) + 0.5) : (int)((v) - 0.5)`. Rounding to
// the nearest even instead erases the step a value that straddles it still has, so the bottom rung of an
// 8-bit grid comes out as exact silence for the material that belongs on it. llround states that law
// without following whatever rounding mode the host happens to have left set.
//
// The clamp is the headroom the donors take for granted. SoX trims the stream by (2 * shaping gain + 1)
// steps before it adds anything, and every engine conversion ends in a CLIP16 or a band-limited clamp, so
// neither can put a sample outside the range. Nothing here trims the level, so the sum of a full-scale
// sample and its own dither is held to the range rather than left for the host to clip.
double snap_depth(double v, double levels, double noise)
{
    const double stepped = static_cast<double>(std::llround(v * levels + noise));
    const double bounded = stepped > levels ? levels : (stepped < -levels ? -levels : stepped);
    return bounded / levels;
}

} // namespace

void quantize_depth(float* l, float* r, int n, int bits, uint32_t* seed, double level, bool dither)
{
    if (bits == 0)
        return;
    const double levels = bits == 8 ? 128.0 : 32768.0;
    // The dither belongs to the sound, so it is weighted by the source's own level and reaches full
    // TPDF one target LSB up. The level is measured ahead of the conversions, otherwise the very case
    // it is asked for - 8 bit at 11 kHz, where the path removes all of the program - would come out
    // empty instead of filled with the noise his sin_8_11.wav holds. A caller passing 0 (a silent
    // block) gets exact zeros back. A cleared dither keeps the grid and drops only the draw, which
    // is what SoX's -D leaves behind.
    const double weight = dither ? std::min(1.0, level * levels) : 0.0;
    for (int i = 0; i < n; i++)
    {
        const double u0 = static_cast<double>(lcg_next(seed) >> 8) / 16777216.0;
        const double u1 = static_cast<double>(lcg_next(seed) >> 8) / 16777216.0;
        const double noise = (u0 + u1 - 1.0) * weight;
        // One draw for both channels, on purpose: a mono source reaches the room as one sample stream
        // carrying its own authored noise, and the engine gives that stream two gains rather than two
        // noises (s_mix.c sums data[sample_idx] by volume[0] and volume[1]). Independent draws would put
        // width into the source, where the engine builds it only later, out of the room's own per-channel
        // randoms.
        l[i] = static_cast<float>(snap_depth(l[i], levels, noise));
        r[i] = static_cast<float>(snap_depth(r[i], levels, noise));
    }
}

} // namespace hldsp
