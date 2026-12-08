#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "public.sdk/source/vst/vstaudioeffect.h"

#include "../dsp/resampler.h"
#include "../dsp/room_dsp.h"
#include "../params.h"

namespace hldsp {

class HLRoomProcessor : public Steinberg::Vst::AudioEffect
{
public:
    HLRoomProcessor();

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(Steinberg::Vst::SpeakerArrangement* inputs,
                                                     Steinberg::int32 numIns,
                                                     Steinberg::Vst::SpeakerArrangement* outputs,
                                                     Steinberg::int32 numOuts) override;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;

    static Steinberg::FUnknown* createInstance(void*)
    {
        return (Steinberg::Vst::IAudioProcessor*)new HLRoomProcessor();
    }

private:
    // Re-allocates the chain on the clock the current rate item asks for.
    void rebuild(float host_rate);
    // The rate the room is clocked by: 22050, the release engine's DMA grid, or 11025 with HL Alpha -
    // for every emulated rate, and the host rate for native, which is the one item that
    // converts nothing and so has no grid under the chain.
    double chain_clock(double host_rate) const;
    // Allocates the chain on that rate and re-applies the row; only called when the rate moved.
    void rechain(double chain_rate);
    // Rebuilds the conversion hops for the current rate item, unless that item is already set.
    void apply_band_rate(double host_rate);
    // Reads the current row out of the selected table into the nine room_* values, the way the
    // engine reads a row out of rgsxpre when room_type moves. The controller does the same to its
    // parameter list, so both sides agree on what a row means when only the row itself is replayed.
    void apply_row();

    HlRoomParams params_;
    std::optional<RoomDspState> state_;
    RoomPreset last_plain_{};

    // The row the editor's popup stands on: the preset itself. The controller publishes the nine
    // room_* values as plain value moves, not as edits of their own, so a pick is one history entry
    // (this row); when the host replays it - undo, redo, an automation lane - apply_row() reads the
    // nine values back out of the table, and getState writes the row into the blob as well.
    int preset_row_ = 0;
    // Index into kSampleRateRates: 0 = native, otherwise the rate the recording was made at, which is
    // what decides the conversion the selected engine runs on it.
    int sample_rate_ = 0;
    // The item band_'s stages were last built for, so a switch rebuilds them once. -1 after a new host
    // rate or a new engine, which between them move every ratio in the path and the rule for each.
    int band_item_ = -1;
    // The rate the chain was last allocated on: the selected engine's mixer grid for every emulated
    // item, the host rate for native. A switch that leaves it where it is must not touch the room's
    // lines.
    double clock_ = kSoundDmaSpeed;
    int game_mono_ = 0;
    // Index into kBitDepthValues: 0 keeps the incoming depth, the others put the source on its grid.
    int bit_depth_ = 0;
    // The dither checkbox: 1 adds the TPDF draw on the depth grid, 0 leaves the bare grid.
    int dither_ = 0;
    // Advanced continuously, so the dither is not the same sequence in every block.
    uint32_t dither_seed_ = 1u;
    // dsp_coeff_table: 0 = rgsxpre, 1 = rgsxpre_hlalpha052. Both sides re-read the row from the table
    // the switch selects; in the processor it also picks the room engine that runs on it and the
    // mixer whose grid that engine steps on and whose rule converts the source onto it.
    int hl_alpha_ = 0;

    GameBandLimit band_;
    // The block the resampler works through: the recording's own grid on the way in (push() returns at
    // most one sample more than the block), the mixer's DMA grid, which the room runs in place over,
    // and host samples on the way back; all grown to the largest block the host has asked for.
    std::vector<float> frame_l_;
    std::vector<float> frame_r_;
    std::vector<float> grid_l_;
    std::vector<float> grid_r_;
    std::vector<float> host_l_;
    std::vector<float> host_r_;
};

} // namespace hldsp
