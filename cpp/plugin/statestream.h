#pragma once

#include "pluginterfaces/base/ibstream.h"

#include "../params.h"

namespace hldsp {

// Read a whole state stream into memory and pull out every `room_*` plain value, the way nih-plug's
// VST3 wrapper slurps its JSON PluginState before deserializing it. A host can position the stream
// anywhere and Bitwig even prepends a preset header, so the length is measured from the current
// position to the end. preset is the editor row the state was written on, and sample_rate, game_mono,
// hl_alpha, bit_depth and dither are the five emulation switches, the third one the engine's
// dsp_coeff_table choice. Returns false when the stream itself could not be read.
bool read_component_state(Steinberg::IBStream* state, float plain[kParamCount],
                          bool found[kParamCount], int* preset, int* sample_rate, int* game_mono,
                          int* hl_alpha, int* bit_depth, int* dither);

} // namespace hldsp
