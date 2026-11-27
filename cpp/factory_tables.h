#pragma once

// The two GoldSrc `env_sound` room coefficient tables. The release one is the array of 29 rows of 9 floats
// at 0x1031c6c0 in hw.dll - every value below matches it - and hw.dll.c:448385-448393 is where the engine
// reads a row back out into the room_* cvars, which is also what names the fields in this order. The alpha
// table is re-ALPHA's rgsxpre (snd_mix.c:1282-1314).
// Initializers are positional, in RoomPreset field order:
//   room_lp, room_mod, room_size, room_refl, room_rvblp, room_delay, room_feedback, room_dlylp,
//   room_left
#include "dsp/room_preset.h"

namespace hldsp {

inline constexpr RoomPreset ROOM_PRESETS[29] = {
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.065f, 0.1f, 0.0f, 0.01f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.02f, 0.75f, 0.0f, 0.01f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.03f, 0.78f, 0.0f, 0.02f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.06f, 0.77f, 0.0f, 0.03f},
    {0.0f, 0.0f, 0.05f, 0.85f, 1.0f, 0.008f, 0.96f, 2.0f, 0.01f},
    {0.0f, 0.0f, 0.05f, 0.88f, 1.0f, 0.01f, 0.98f, 2.0f, 0.02f},
    {0.0f, 0.0f, 0.05f, 0.92f, 1.0f, 0.015f, 0.995f, 2.0f, 0.04f},
    {0.0f, 0.0f, 0.05f, 0.84f, 1.0f, 0.0f, 0.0f, 2.0f, 0.012f},
    {0.0f, 0.0f, 0.05f, 0.9f, 1.0f, 0.0f, 0.0f, 2.0f, 0.008f},
    {0.0f, 0.0f, 0.05f, 0.95f, 1.0f, 0.0f, 0.0f, 2.0f, 0.004f},
    {0.0f, 0.0f, 0.05f, 0.7f, 0.0f, 0.0f, 0.0f, 2.0f, 0.012f},
    {0.0f, 0.0f, 0.055f, 0.78f, 0.0f, 0.0f, 0.0f, 2.0f, 0.008f},
    {0.0f, 0.0f, 0.05f, 0.86f, 0.0f, 0.0f, 0.0f, 2.0f, 0.002f},
    {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 2.0f, 0.01f},
    {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.06f, 0.85f, 2.0f, 0.02f},
    {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.2f, 0.6f, 2.0f, 0.05f},
    {0.0f, 0.0f, 0.05f, 0.8f, 1.0f, 0.0f, 0.48f, 2.0f, 0.016f},
    {0.0f, 0.0f, 0.06f, 0.9f, 1.0f, 0.0f, 0.52f, 2.0f, 0.01f},
    {0.0f, 0.0f, 0.07f, 0.94f, 1.0f, 0.3f, 0.6f, 2.0f, 0.008f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.3f, 0.42f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.35f, 0.48f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.38f, 0.6f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.05f, 0.9f, 1.0f, 0.2f, 0.28f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.07f, 0.9f, 1.0f, 0.3f, 0.4f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.09f, 0.9f, 1.0f, 0.35f, 0.5f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.01f, 0.9f, 0.0f, 0.0f, 0.0f, 2.0f, 0.05f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.009f, 0.999f, 2.0f, 0.04f},
    {0.0f, 0.0f, 0.001f, 0.999f, 0.0f, 0.2f, 0.8f, 2.0f, 0.05f},
};

// Half-Life 0.52 (alpha) build of the same table: re-ALPHA's rgsxpre (snd_mix.c:1282-1314), which Xash3D
// also carries as rgsxpre_hlalpha052. 16 rows differ from the release one and only ever in mod, delay,
// feedback, dlylp or left; the reverb gain is not a row field, it belongs to the engine this table ships
// with and lives in AlphaRoomState::do_reverb.
inline constexpr RoomPreset ROOM_PRESETS_ALPHA[29] = {
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.08f, 0.8f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.02f, 0.75f, 0.0f, 0.001f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.03f, 0.78f, 0.0f, 0.002f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.06f, 0.77f, 0.0f, 0.003f},
    {0.0f, 0.0f, 0.05f, 0.85f, 1.0f, 0.008f, 0.96f, 2.0f, 0.01f},
    {0.0f, 0.0f, 0.05f, 0.88f, 1.0f, 0.01f, 0.98f, 2.0f, 0.02f},
    {0.0f, 0.0f, 0.05f, 0.92f, 1.0f, 0.015f, 0.995f, 2.0f, 0.04f},
    {0.0f, 0.0f, 0.05f, 0.84f, 1.0f, 0.0f, 0.0f, 2.0f, 0.003f},
    {0.0f, 0.0f, 0.05f, 0.9f, 1.0f, 0.0f, 0.0f, 2.0f, 0.002f},
    {0.0f, 0.0f, 0.05f, 0.95f, 1.0f, 0.0f, 0.0f, 2.0f, 0.001f},
    {0.0f, 0.0f, 0.05f, 0.7f, 0.0f, 0.0f, 0.0f, 2.0f, 0.003f},
    {0.0f, 0.0f, 0.055f, 0.78f, 0.0f, 0.0f, 0.0f, 2.0f, 0.002f},
    {0.0f, 0.0f, 0.05f, 0.86f, 0.0f, 0.0f, 0.0f, 2.0f, 0.001f},
    {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 2.0f, 0.01f},
    {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.06f, 0.85f, 2.0f, 0.02f},
    {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.2f, 0.6f, 2.0f, 0.05f},
    {0.0f, 0.0f, 0.05f, 0.8f, 1.0f, 0.15f, 0.48f, 2.0f, 0.008f},
    {0.0f, 0.0f, 0.06f, 0.9f, 1.0f, 0.22f, 0.52f, 2.0f, 0.005f},
    {0.0f, 0.0f, 0.07f, 0.94f, 1.0f, 0.3f, 0.6f, 2.0f, 0.001f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.3f, 0.42f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.35f, 0.48f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.38f, 0.6f, 2.0f, 0.0f},
    {0.0f, 0.0f, 0.05f, 0.9f, 1.0f, 0.2f, 0.28f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.07f, 0.9f, 1.0f, 0.3f, 0.4f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.09f, 0.9f, 1.0f, 0.35f, 0.5f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.01f, 0.9f, 0.0f, 0.0f, 0.0f, 2.0f, 0.05f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.009f, 0.999f, 2.0f, 0.04f},
    {0.0f, 0.0f, 0.001f, 0.999f, 0.0f, 0.2f, 0.8f, 2.0f, 0.05f},
};

// A fresh instance starts dry, like the engine with room_type 0: the old default was row 1, which
// already had a 65 ms slap echo in it. Row 0 is byte-identical in both tables.
inline constexpr const RoomPreset& DEFAULT_ROOM = ROOM_PRESETS[0];

} // namespace hldsp
