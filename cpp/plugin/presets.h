#pragma once

#include <array>

namespace hldsp {

// The editor's preset row: the 29 rooms of the engine's rgsxpre table, in engine index order, named after
// the comments that tag the rows. The labels are compiled in, so the plug-in needs no preset files; the
// coefficients are read from ROOM_PRESETS or ROOM_PRESETS_ALPHA, whichever table is selected, just as the
// engine indexes its own by room_type: &DAT_1031c6c0 + index * 0x24 (hw.dll.c:448382-448393).
inline constexpr std::array<const char*, 29> FACTORY_PRESET_NAMES = {{
    "00: Off",  "01: Generic",       "02: Metal: Small",   "03: Metal: Medium",
    "04: Metal: Large", "05: Tunnel: Small",  "06: Tunnel: Medium", "07: Tunnel: Large",
    "08: Chamber: Small", "09: Chamber: Medium", "10: Chamber: Large",
    "11: Bright: Small", "12: Bright: Medium", "13: Bright: Large",
    "14: Water: 1",     "15: Water: 2",       "16: Water: 3",
    "17: Concrete: Small", "18: Concrete: Medium", "19: Concrete: Large",
    "20: Big: 1",       "21: Big: 2",         "22: Big: 3",
    "23: Cavern: Small", "24: Cavern: Medium", "25: Cavern: Large",
    "26: Weirdo: 1",    "27: Weirdo: 2",      "28: Weirdo: 3",
}};

} // namespace hldsp
