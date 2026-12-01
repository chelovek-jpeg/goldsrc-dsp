#include "statestream.h"

#include <vector>

#include "../preset_state.h"

namespace hldsp {

bool read_component_state(Steinberg::IBStream* state, float plain[kParamCount],
                          bool found[kParamCount], int* preset, int* sample_rate, int* game_mono,
                          int* hl_alpha, int* bit_depth, int* dither) {
    for (int i = 0; i < kParamCount; i++) {
        plain[i] = 0.0f;
        found[i] = false;
    }
    // States written before the switches existed simply have no key, and the defaults are the plain
    // engine: the first row, native rate, stereo input, release coefficient table, bare depth grid
    // without the dither.
    *preset = 0;
    *sample_rate = 0;
    *game_mono = 0;
    *hl_alpha = 0;
    *bit_depth = 0;
    *dither = 0;
    if (!state)
        return false;

    Steinberg::int64 current_pos = 0;
    Steinberg::int64 eof_pos = 0;
    if (state->tell(&current_pos) != Steinberg::kResultOk ||
        state->seek(0, Steinberg::IBStream::kIBSeekEnd, &eof_pos) != Steinberg::kResultOk ||
        state->seek(current_pos, Steinberg::IBStream::kIBSeekSet, nullptr) != Steinberg::kResultOk)
        return false;

    const Steinberg::int32 byte_size = static_cast<Steinberg::int32>(eof_pos - current_pos);
    if (byte_size <= 0)
        return false;

    std::vector<char> buffer(static_cast<size_t>(byte_size), '\0');
    Steinberg::int32 bytes_read = 0;
    // Some hosts report kResultFalse for a successful read of a zero-length stream, so only the
    // number of bytes actually read is checked, like the Rust wrapper does.
    if (state->read(buffer.data(), byte_size, &bytes_read) != Steinberg::kResultOk ||
        bytes_read != byte_size)
        return false;

    for (int i = 0; i < kParamCount; i++) {
        float value = 0.0f;
        if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), param_name(i),
                                &value)) {
            plain[i] = value;
            found[i] = true;
        }
    }

    float value = 0.0f;
    if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), kPresetKey, &value))
        *preset = static_cast<int>(value + 0.5f);
    value = 0.0f;
    if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), kSampleRateKey, &value))
        *sample_rate = static_cast<int>(value + 0.5f);
    value = 0.0f;
    if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), kGameMonoKey, &value))
        *game_mono = static_cast<int>(value + 0.5f);
    value = 0.0f;
    if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), kAlphaKey, &value))
        *hl_alpha = static_cast<int>(value + 0.5f);
    value = 0.0f;
    if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), kBitDepthKey, &value))
        *bit_depth = static_cast<int>(value + 0.5f);
    value = 0.0f;
    if (plugin_state_lookup(buffer.data(), static_cast<size_t>(bytes_read), kDitherKey, &value))
        *dither = static_cast<int>(value + 0.5f);
    return true;
}

} // namespace hldsp
