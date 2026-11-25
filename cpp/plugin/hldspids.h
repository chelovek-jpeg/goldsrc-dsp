#pragma once

#include "pluginterfaces/base/funknown.h"

namespace hldsp {

// Own class IDs, chosen so this build never collides with the original Rust plug-in (whose
// VST3_CLASS_ID is the ASCII of "HL_DSP_PLUGIN_ID") nor with the env_sound, env_sound2 and
// env_sound3 builds.
// The four groups are the ASCII codes of the 16 characters "ENVSND4_PLUGINID"; the controller id
// shares them and ends in "CT" instead of "ID".
static DECLARE_UID(kHLRoomProcessorUID, 0x454E5653, 0x4E44345F, 0x504C5547, 0x494E4944);
static DECLARE_UID(kHLRoomControllerUID, 0x454E5653, 0x4E44345F, 0x504C5547, 0x494E4354);

} // namespace hldsp
