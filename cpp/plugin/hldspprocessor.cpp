#include "hldspprocessor.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "pluginterfaces/vst/ivstparameterchanges.h"

#include "../dsp/room_dsp.h"
#include "../factory_tables.h"
#include "../preset_state.h"
#include "../resource/version.h"
#include "hldspids.h"
#include "presets.h"
#include "statestream.h"

using namespace Steinberg;

namespace hldsp {

HLRoomProcessor::HLRoomProcessor()
{
    setControllerClass(FUID::fromTUID(kHLRoomControllerUID));
}

tresult PLUGIN_API HLRoomProcessor::initialize(FUnknown* context)
{
    tresult result = AudioEffect::initialize(context);
    if (result == kResultTrue)
    {
        addAudioInput(STR16("AudioInput"), Vst::SpeakerArr::kStereo);
        addAudioOutput(STR16("AudioOutput"), Vst::SpeakerArr::kStereo);
    }
    return result;
}

tresult PLUGIN_API HLRoomProcessor::setBusArrangements(Vst::SpeakerArrangement* inputs, int32 numIns,
                                                       Vst::SpeakerArrangement* outputs, int32 numOuts)
{
    // The two layouts of the original plugin: stereo in/out or mono in/out.
    if (numIns == 1 && numOuts == 1 && inputs[0] == outputs[0] &&
        (inputs[0] == Vst::SpeakerArr::kMono || inputs[0] == Vst::SpeakerArr::kStereo))
    {
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    }
    return kResultFalse;
}

void HLRoomProcessor::rebuild(float host_rate)
{
    // The room is handed the mixer's own stream, so for every emulated rate its loops, mods and filters
    // are clocked by that mixer's grid and never by the host: room times are DMA-grid seconds. The
    // release engine paints at the device's shm->speed = 11025 and doubles each painted sample onto the
    // 22050 DMA grid by (a + b) >> 1 (hw.dll.c:448925-448938), which is the stream the room walks when the
    // engine takes that doubled pass (:448951 hands SX_RoomProcess the painted count * 2, while the other
    // pass gives it the undiscounted count at :448921); Half-Life 0.52 opens its device at snd_win.c:31
    // SND_SPEED = 11025 and
    // hands SX_RoomProcess end - paintedtime samples of that mix (snd_mix.c:410), with no doubling step
    // in between. Which of the two the switch selects is chain_clock()'s answer. What the host rate
    // decides is then only the two adapters around the chain - the block coming onto the grid and the
    // room's stream going back out. The native item is the exception, see chain_clock().
    rechain(chain_clock(host_rate));
    band_item_ = -1;
    apply_band_rate(host_rate);
}

double HLRoomProcessor::chain_clock(double host_rate) const
{
    // The mixer's grid for every recording the emulation stands in for. Native converts nothing, so
    // there is no grid under the room and its clock is the host's: that is what lets a recording
    // faster than the mixer keep the band above it, and what makes the room itself a host-clocked room.
    // Which grid the mixer is belongs to the engine the HL Alpha switch picks.
    if (sample_rate_ == 0)
        return host_rate;
    return hl_alpha_ != 0 ? kSound11k : kSoundDmaSpeed;
}

void HLRoomProcessor::rechain(double chain_rate)
{
    // Every loop length, mod period and filter absolute in the room is a quantity of this rate, so
    // moving it reallocates the lines rather than retuning them, and the row is re-applied once. The
    // same rebuild is what a coefficient-table switch does to the engine those lines belong to.
    clock_ = chain_rate;
    params_.set_sample_rate(static_cast<float>(chain_rate));
    params_.reset_smothers();
    state_.emplace(static_cast<float>(chain_rate));
    state_->set_alpha(hl_alpha_ != 0);
    last_plain_ = params_.plain_preset();
    state_->apply_preset(last_plain_);
}

void HLRoomProcessor::apply_band_rate(double host_rate)
{
    // configure() builds the hop chain the selected rate item implies and drops its history, so it
    // runs only when the item or the host rate has actually changed; rebuild() forces it for a new
    // host rate, which moves every ratio in the chain, and for a new engine, whose rule says what
    // those ratios are converted with.
    if (band_item_ == sample_rate_)
        return;
    band_item_ = sample_rate_;
    band_.configure(host_rate, kSampleRateRates[static_cast<size_t>(sample_rate_)],
                    hl_alpha_ != 0 ? kAlphaMixer : kReleaseMixer);

    // Only crossing to or from native moves the room's clock; the three emulated items share their
    // engine's grid, so switching between them leaves the chain exactly as it stands.
    const double chain_rate = chain_clock(host_rate);
    if (chain_rate != clock_)
        rechain(chain_rate);
}

void HLRoomProcessor::apply_row()
{
    // hw.dll.c:448385-448393 reads a row of rgsxpre straight into the room_* cvars, and this is the
    // same read on the table the current engine owns. The controller's set_preset_values() reads the
    // row into its parameter list the same way, so a host that replays only the row moves both.
    const RoomPreset& p =
        (hl_alpha_ != 0 ? ROOM_PRESETS_ALPHA : ROOM_PRESETS)[static_cast<size_t>(preset_row_)];
    params_.set_plain(HlRoomParams::kRoomLp, p.room_lp);
    params_.set_plain(HlRoomParams::kRoomMod, p.room_mod);
    params_.set_plain(HlRoomParams::kRoomSize, p.room_size);
    params_.set_plain(HlRoomParams::kRoomRefl, p.room_refl);
    params_.set_plain(HlRoomParams::kRoomRvblp, p.room_rvblp);
    params_.set_plain(HlRoomParams::kRoomDelay, p.room_delay);
    params_.set_plain(HlRoomParams::kRoomFeedback, p.room_feedback);
    params_.set_plain(HlRoomParams::kRoomDlylp, p.room_dlylp);
    params_.set_plain(HlRoomParams::kRoomLeft, p.room_left);
}

tresult PLUGIN_API HLRoomProcessor::setActive(TBool state)
{
    if (state)
    {
        const double sr = processSetup.sampleRate;
        rebuild(sr > 0.0 ? static_cast<float>(sr) : 44100.0f);
    }
    else
    {
        state_.reset();
    }
    return AudioEffect::setActive(state);
}

tresult PLUGIN_API HLRoomProcessor::process(Vst::ProcessData& data)
{
    if (!state_)
        rebuild(processSetup.sampleRate > 0.0 ? static_cast<float>(processSetup.sampleRate) : 44100.0f);

    const double host_rate = processSetup.sampleRate > 0.0 ? processSetup.sampleRate : 44100.0;

    if (data.inputParameterChanges)
    {
        const int32 numParamsChanged = data.inputParameterChanges->getParameterCount();
        for (int32 index = 0; index < numParamsChanged; index++)
        {
            Vst::IParamValueQueue* queue = data.inputParameterChanges->getParameterData(index);
            if (!queue)
                continue;
            const Vst::ParamID id = queue->getParameterId();
            if (id >= kVstParamCount)
                continue;
            const int32 count = queue->getPointCount();
            Vst::ParamValue value;
            int32 sampleOffset;
            if (count <= 0 || queue->getPoint(count - 1, sampleOffset, value) != kResultTrue)
                continue;

            if (id == kPresetTag)
            {
                // The row is the whole preset. The controller publishes the nine values without
                // begin/end pairs of their own, so the host keeps one edit for a pick and replays
                // only this row on undo or redo; reading the table here is what makes that one
                // edit enough, since the nine values follow the row and not the other way round.
                // A host that pushes its whole parameter set on load sends the row too - there the
                // saved room_* values stand, so only an actual move reads the table.
                const int row = game_index(static_cast<float>(value),
                                           static_cast<int>(FACTORY_PRESET_NAMES.size()));
                if (row != preset_row_)
                {
                    preset_row_ = row;
                    apply_row();
                }
            }
            else if (id == kSampleRateTag)
            {
                // Between the three emulated rates this moves only the stages band_ runs, since they all
                // hand the room the same 22050 mixer grid, or 11025 with HL Alpha. Picking native
                // additionally moves the chain onto the host clock; apply_band_rate() does whichever of
                // the two the crossing asks for.
                sample_rate_ = game_index(static_cast<float>(value), kSampleRateCount);
                apply_band_rate(host_rate);
            }
            else if (id == kGameMonoTag)
            {
                game_mono_ = game_index(static_cast<float>(value), kGameMonoCount);
            }
            else if (id == kBitDepthTag)
            {
                bit_depth_ = game_index(static_cast<float>(value), kBitDepthCount);
            }
            else if (id == kDitherTag)
            {
                dither_ = game_index(static_cast<float>(value), 2);
            }
            else if (id == kAlphaTag)
            {
                const int alpha = game_index(static_cast<float>(value), 2);
                if (alpha != hl_alpha_)
                {
                    hl_alpha_ = alpha;
                    rebuild(static_cast<float>(host_rate));
                    // The table under the same row just changed, so the row has to be read again,
                    // like room_typeprev = -1 plus SX_ReloadRoomFX in the engine.
                    apply_row();
                }
            }
            else
            {
                params_.set_normalized(static_cast<int>(id), static_cast<float>(value));
            }
        }
    }

    // A parameter flush: the host may hand over no samples and no buses at all, with both pointers null.
    if (data.numSamples <= 0 || data.numInputs <= 0 || data.numOutputs <= 0 || !data.inputs || !data.outputs)
        return kResultTrue;

    const int32 num_channels = data.outputs[0].numChannels;
    if (num_channels != 1 && num_channels != 2)
        return kResultTrue;

    // Structural changes use the unmodulated plain values, once per block, like the Rust process().
    const RoomPreset plain = params_.plain_preset();
    if (plain.differs_from(last_plain_))
    {
        state_->apply_preset(plain);
        last_plain_ = plain;
    }

    const bool mono_bus = num_channels == 1;
    float* in0 = data.inputs[0].channelBuffers32[0];
    float* in1 = mono_bus ? in0 : data.inputs[0].channelBuffers32[1];
    float* out0 = data.outputs[0].channelBuffers32[0];
    float* out1 = mono_bus ? nullptr : data.outputs[0].channelBuffers32[1];

    const int32 num_samples = data.numSamples;
    // One output value per input value: a mono bus carries the chain's mono sum, like the Rust
    // wrapper's single-channel layout.
    auto write = [&](int32 index, float l, float r) {
        if (mono_bus)
            out0[index] = (l + r) * 0.5f;
        else
        {
            out0[index] = l;
            out1[index] = r;
        }
    };

    const int bits = kBitDepthValues[static_cast<size_t>(bit_depth_)];
    const bool mono_in = game_mono_ != 0;
    // The program level of this block, taken before any of the engine's conversions: it is what the
    // dither is weighted by, so the noise follows the level of the recording rather than whatever the
    // grid leaves standing, while a silent block stays exactly silent.
    float peak = 0.0f;
    for (int32 i = 0; i < num_samples; i++)
        peak = std::max(peak, std::max(std::fabs(in0[i]), std::fabs(in1[i])));
    const double level = static_cast<double>(peak);
    // The depth and the mono sum are properties of the recording, so they belong on its own sample
    // stream: at an emulated rate that is the grid push() thins the host block onto, before the
    // engine's caches are built from it, which keeps the quantization error on the grid the recording
    // was made on instead of the host's.
    auto source_grid = [&](float& l, float& r) {
        if (mono_in)
        {
            const float m = (l + r) * 0.5f;
            l = m;
            r = m;
        }
        quantize_depth(&l, &r, 1, bits, &dither_seed_, level, dither_ != 0);
    };
    // The native item is the exception: no stage runs, so the host block itself is what the room walks
    // and the room is clocked by the host rate. That is what keeps the band above 22 kHz of a recording
    // made faster than the mixer - the room is then a host-clocked room, as it was before this chain
    // moved onto the mixer's grid. No stage and no scratch buffer is involved.
    if (band_.passthrough())
    {
        for (int32 i = 0; i < num_samples; i++)
        {
            float l = in0[i];
            float r = in1[i];
            source_grid(l, r);
            const RoomPreset p = params_.smoothed_preset();
            state_->process_sample_pair(l, r, p);
            write(i, l, r);
        }
        return kResultTrue;
    }

    // The scratch the stages work through: the recording's grid on the way in (push() returns at most
    // one frame more than the block) and host samples on the way out.
    const size_t need = static_cast<size_t>(num_samples) + 2;
    // The mixer's grid in between, which the room runs over in place: a hop up to it can double what it
    // is given, plus the couple of frames its look-ahead keeps back.
    const size_t grid_need = 2 * static_cast<size_t>(num_samples) + 8;
    if (frame_l_.size() < need)
    {
        frame_l_.resize(need);
        frame_r_.resize(need);
        host_l_.resize(need);
        host_r_.resize(need);
    }
    if (grid_l_.size() < grid_need)
    {
        grid_l_.resize(grid_need);
        grid_r_.resize(grid_need);
    }

    // The emulated rates run four stages, in the order the signal really goes through them (see
    // cpp/dsp/resampler.h): the host block is put on the recording's own grid and band-limited to it, so
    // a band a real 22 or 11 kHz file never held cannot mirror; the engine's primitives run on those
    // frames - the release engine's filterless nearest pick down to 11025, the 2-point ramp up to it
    // for a source below, and the mixer's own step onto the 22050 DMA grid, or with HL Alpha one
    // filterless pick onto its 11025 device rate in whichever direction the file's rate lies from it -
    // and that is where the mirrored band of a 44 kHz recording comes from; the room walks that stream,
    // which is exactly what SX_RoomProcess is handed in the engine; and the room's output is handed
    // back at the host clock by a clean kernel, since in the game that last step is SDL's resampler
    // rather than the engine's. The depth and the mono sum stay on the recording's grid, which is what
    // push() returns (a copy when the host sits on that grid). The path is delay() host samples late:
    // the picks' and blends' look-aheads added up, not a filter's.
    const int32 frames = band_.push(in0, in1, num_samples, frame_l_.data(), frame_r_.data());
    for (int32 i = 0; i < frames; i++)
        source_grid(frame_l_[i], frame_r_[i]);

    // One smoother step and one chain step per frame of the mixer's stream, never per host sample.
    const int32 grid = band_.run_hops(frame_l_.data(), frame_r_.data(), frames, grid_l_.data(),
                                      grid_r_.data());
    for (int32 i = 0; i < grid; i++)
    {
        const RoomPreset p = params_.smoothed_preset();
        state_->process_sample_pair(grid_l_[i], grid_r_[i], p);
    }

    band_.pull(grid_l_.data(), grid_r_.data(), grid, host_l_.data(), host_r_.data(), num_samples);
    for (int32 i = 0; i < num_samples; i++)
        write(i, host_l_[i], host_r_[i]);

    return kResultTrue;
}

tresult PLUGIN_API HLRoomProcessor::setState(IBStream* state)
{
    float plain[kParamCount];
    bool found[kParamCount];
    int preset = 0;
    int sample_rate = 0;
    int game_mono = 0;
    int hl_alpha = 0;
    int bit_depth = 0;
    int dither = 0;
    if (!read_component_state(state, plain, found, &preset, &sample_rate, &game_mono, &hl_alpha,
                              &bit_depth, &dither))
        return kResultFalse;

    for (int i = 0; i < kParamCount; i++)
    {
        if (found[i])
            params_.set_plain(i, plain[i]);
    }

    if (preset < 0 || preset >= static_cast<int>(FACTORY_PRESET_NAMES.size()))
        preset = 0;
    if (sample_rate < 0 || sample_rate >= kSampleRateCount)
        sample_rate = 0;
    if (game_mono < 0 || game_mono >= kGameMonoCount)
        game_mono = 0;
    if (bit_depth < 0 || bit_depth >= kBitDepthCount)
        bit_depth = 0;

    const int alpha = hl_alpha != 0 ? 1 : 0;
    const bool table_changed = alpha != hl_alpha_;
    preset_row_ = preset;
    sample_rate_ = sample_rate;
    game_mono_ = game_mono;
    bit_depth_ = bit_depth;
    dither_ = dither != 0 ? 1 : 0;
    hl_alpha_ = alpha;
    // The processor may be handed its state before it is activated; when it is not, the switches
    // below only change what reaches the chain, they do not retime it. A new rate item does rebuild
    // the conversion hops, and a coefficient-table switch picks a different engine, which moves both
    // the grid the room runs on and the rule that converts the source onto it.
    if (state_)
    {
        const double host = processSetup.sampleRate > 0.0 ? processSetup.sampleRate : 44100.0;
        if (table_changed)
            rebuild(static_cast<float>(host));
        else
            apply_band_rate(host);
    }
    return kResultOk;
}

tresult PLUGIN_API HLRoomProcessor::getState(IBStream* state)
{
    if (!state)
        return kResultFalse;

    const std::string json =
        plugin_state_json(params_.plain_preset(), preset_row_, sample_rate_, game_mono_, hl_alpha_,
                          bit_depth_, dither_, FULL_VERSION_STR);
    Steinberg::int32 written = 0;
    if (state->write(const_cast<char*>(json.data()), static_cast<Steinberg::int32>(json.size()),
                     &written) != Steinberg::kResultOk ||
        written != static_cast<Steinberg::int32>(json.size()))
    {
        return kResultFalse;
    }
    return kResultOk;
}

} // namespace hldsp
