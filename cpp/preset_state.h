#pragma once

#include <cstddef>
#include <string>

#include "dsp/room_preset.h"

namespace hldsp {

// src/preset_state.rs: nih-plug's PluginState as JSON. Map keys come out sorted, like serde's
// BTreeMap iteration order. sample_rate, game_mono, hl_alpha, bit_depth and dither are the five
// emulation switches: they sit outside rgsxpre (like the engine's own hisound cvar, hw.dll.c:447300), so
// they travel next to the room fields, and hl_alpha records which rgsxpre table those fields were read
// from. preset is the row the editor's popup stands on, kept because the room fields alone do not say
// which row was picked - a host that only persists this blob would otherwise reload the room and lose
// its name and its picture.
std::string plugin_state_json(const RoomPreset& p, int preset, int sample_rate, int game_mono,
                              int hl_alpha, int bit_depth, int dither, const char* version);

// src/wrapper/state.rs::deserialize_json, reduced to what the wrappers do with it: look up one
// parameter's plain value by its string ID. Returns false when the key is absent or malformed.
bool plugin_state_lookup(const char* json, size_t len, const char* key, float* out);

} // namespace hldsp
