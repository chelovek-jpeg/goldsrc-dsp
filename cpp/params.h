#pragma once

#include <array>
#include <cstdint>

#include "dsp/resampler.h"
#include "dsp/room_preset.h"

namespace hldsp {

// Metadata for the nine `room_*` parameters, as declared in src/lib.rs::HlRoomParams.
constexpr int kParamCount = 9;

const char* param_name(int index);
float param_min(int index);
float param_max(int index);
// True for the four room_* cvars the engine treats as gates: rvblp and dlylp truncate to int, room_lp
// and room_mod are tested against zero. All four take a two-position parameter.
bool param_is_flag(int index);
float param_default(int index);
float param_normalize(int index, float plain);
float param_denormalize(int index, float normalized);

// nih_plug::params::smoothing::{Smoother, SmoothingStyle::Exponential}
class Smoother {
public:
    void reset(float value);
    void set_target(float sample_rate, float target);
    float next();

private:
    // Exponential(50 ms): `step_size` is the coefficient the previous value is multiplied by; it
    // reaches 99.99% of the target in num_steps, and the last step snaps to the target.
    static int32_t num_steps(float sample_rate, float time_ms);
    static float step_size(uint32_t steps);

    int32_t steps_left_ = 0;
    float step_size_ = 0.0f;
    float current_ = 0.0f;
    float target_ = 0.0f;
};

// The nine FloatParams of the original plugin.
class HlRoomParams {
public:
    enum Index {
        kRoomLp = 0,
        kRoomMod,
        kRoomSize,
        kRoomRefl,
        kRoomRvblp,
        kRoomDelay,
        kRoomFeedback,
        kRoomDlylp,
        kRoomLeft,
    };

    static constexpr float kSmoothingMs = 50.0f;

    HlRoomParams();

    void set_sample_rate(float sample_rate);

    // Host/preset input. Values only move through here, so a change always restarts the smoother.
    bool set_normalized(int index, float normalized);
    bool set_plain(int index, float plain);
    // Snaps every smoother to its current value; used on initialize and reset.
    void reset_smothers();

    RoomPreset plain_preset() const;
    // Advances every smoother by one sample, like nih-plug's per-sample `smoothed.next()`.
    RoomPreset smoothed_preset();

private:
    struct Entry {
        float plain = 0.0f;
        Smoother smoothed;
    };

    std::array<Entry, kParamCount> entries_;
    // The grid the chain steps on, so a 50 ms window is 50 ms of room time, which is what sizes a line
    // (int)(sec * 11025) * 2 (hw.dll.c:447801,447842,447901,447973). The processor writes it for the
    // selected rate item: the mixer's grid, or the host rate for native.
    float sample_rate_ = static_cast<float>(kSoundDmaSpeed);
};

// Game emulation. The engine converts every recorded source according to the rate it was made at
// (S_LoadSound's stepscale test, hw.dll.c:447487-447498, and ResampleSfx at :447278-447374) and runs its
// mixer at a fixed rate: it paints at the device's shm->speed = 11025 and doubles every painted sample
// onto the 22050 DMA grid by the ramp (hw.dll.c:448925-448938), and that doubled stream is what
// SX_RoomProcess is handed (:448951). So above the paint rate a source is picked down to 11025 with no
// anti-alias filter at all, below it is ramped up to the mixer rate, and a source already at the mixer
// rate needs no conversion of its own. The rate switch
// selects that recording rate, rebuilds its grid under the host block and runs those primitives on it;
// it retimes nothing: the room steps once per frame of the mixer's grid for every emulated rate, while
// the native item converts nothing and leaves the chain on the host clock.
// The bit-depth switch puts the source on the grid a low-bit recording is stored on. They are not
// RoomPreset fields and are never smoothed: they decide what reaches the chain and what computes on it,
// not what it computes. HL Alpha is the swap Xash3D FWGS calls its `dsp_coeff_table` cvar - the release
// engine has no such switch and builds with one table - and it swaps rgsxpre for rgsxpre_hlalpha052 and
// with them the room engine itself, the 16 bit one of Half-Life 0.52 that Alpha's
// wet gain, filters and crossfades belong to. That engine is a different mixer too - it opens the
// device at snd_win.c:31 SND_SPEED = 11025, converts a cache with the one filterless ResampleSfx pick in
// either direction and has no paint doubling - so the switch moves the grid the room steps on and the
// rule that puts a source on it, not just the coefficients it reads. dither adds the TPDF draw on top of
// that grid; clearing it leaves the bare grid, the way SoX's -D does.
// Tag layout: 0..8 room_*, 9 the preset row, 10..14 the emulation switches. The processor skips
// the preset row too, so the tag is declared here rather than in the controller header.
constexpr int kPresetTag = kParamCount;
constexpr int kSampleRateTag = kParamCount + 1;
constexpr int kGameMonoTag = kParamCount + 2;
constexpr int kAlphaTag = kParamCount + 3;
constexpr int kBitDepthTag = kParamCount + 4;
constexpr int kDitherTag = kParamCount + 5;
constexpr int kVstParamCount = kParamCount + 6; // room_* + preset + the five switches

// The rate switch names the rate the recording was made at. For an emulated rate the host block is
// first put on that grid and band-limited to it, ResampleSfx (hw.dll.c:447295-447313, :447355-447371)
// then runs its one conversion on those samples up to the mixer's own stream, the room steps over that
// stream, and only the room's output is handed back at the host clock. It retimes nothing: the same
// host slots still carry the same wall-clock
// span, the chain is just fed the samples - and the sample rate - the engine would have had. Native runs
// none of those stages, which is the price and the point of it: the band above 22 kHz stays, and with it
// the room's clock becomes the host's.
// Item 0 is the exception: it converts nothing, so the recording keeps the band the host gave it -
// including everything above the mixer's 22 kHz - and the room is clocked by the host rate, not by the
// mixer's grid. The others are the engine's source rates 44100, 22050 and 11025. 44100 keeps
// its full band and is folded onto 11025 by the filterless pick, so its top band mirrors into the
// bass; 22050 is held to the 22 kHz band the engine reads untouched; 11025 is held to its own band and
// only ramped back up to the mixer rate. With HL Alpha checked the same three items run on that engine's
// rule instead, where 11025 *is* the mixer: 44100 is picked 4:1 onto it and 22050 2:1, both with no
// filter and no ramp after, and only 11025 needs no conversion of its own.
// The 44100 row names that pick's result in parentheses - "11k" for the 11025 grid: it is what the room is
// actually handed, and the only reason the item sounds worse than the 11025 one. A real 11025 recording
// reached its grid through a lowpass, so its 0..5.5 kHz holds only itself, while here 44100's whole
// 0..22 kHz is stacked into that same band by the filterless pick. The row stays honest for both engines,
// since 4:1 and 2:1 onto 11025 leave the same answer.
constexpr int kSampleRateCount = 4;
inline constexpr const char* kSampleRateNames[kSampleRateCount] = {
    "native", "44100 (folded 11k)", "22050", "11025"};
inline constexpr float kSampleRateRates[kSampleRateCount] = {0.0f, 44100.0f, 22050.0f, 11025.0f};

constexpr int kGameMonoCount = 2;
inline constexpr const char* kGameMonoNames[kGameMonoCount] = {"stereo", "mono"};

// The mixer reads a 16 bit source as int16 / 32768 and an 8 bit one as (u - 128) / 128, so these are
// the two grids a recording can sit on; 0 leaves the samples at whatever depth they arrive in.
constexpr int kBitDepthCount = 3;
inline constexpr const char* kBitDepthNames[kBitDepthCount] = {"native", "16 bit", "8 bit"};
inline constexpr int kBitDepthValues[kBitDepthCount] = {0, 16, 8};

// One spelling for both the state writer and the state reader.
// The preset row is the editor's own, but its number travels in the same blob: a host that persists
// nothing but the processor's state - FL Studio is one - otherwise restores the nine room_* values and
// leaves the popup on row 0, so the saved picture and the saved name go missing with them.
inline constexpr const char* kPresetKey = "preset";
inline constexpr const char* kSampleRateKey = "sample_rate";
inline constexpr const char* kGameMonoKey = "game_mono";
inline constexpr const char* kAlphaKey = "hl_alpha";
inline constexpr const char* kBitDepthKey = "bit_depth";
inline constexpr const char* kDitherKey = "dither";

// A StringListParameter maps item i to normalized i/(count-1); this is the inverse.
constexpr int game_index(float normalized, int count) {
    // Bounded before the cast, and bounded by the two tests a non-number fails: an unbounded value would
    // hand static_cast<int> a result outside the integers, which is no result at all. Every finite value
    // still lands on the row the clamp below already gave it, because past either end there is nothing left
    // to select.
    const float bounded = normalized >= 0.0f ? (normalized <= 1.0f ? normalized : 1.0f) : 0.0f;
    const int index = static_cast<int>(bounded * static_cast<float>(count - 1) + 0.5f);
    return index < 0 ? 0 : (index >= count ? count - 1 : index);
}

} // namespace hldsp
