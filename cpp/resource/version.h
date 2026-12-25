#pragma once

#include "pluginterfaces/base/fplatform.h"

// The release number is the day it was made, so the four fields of the Windows resource stay in order
// without anyone remembering to bump a counter, and the last one is what separates a second release from
// the first on the same day.
#define MAJOR_VERSION_INT 2026
#define SUB_VERSION_INT 12
#define RELEASE_NUMBER_INT 25
#define BUILD_NUMBER_INT 0

#define FULL_VERSION_STR "2026.12.25"

#define stringOriginalFilename "goldsrc_dsp.vst3"
#if SMTG_PLATFORM_64
#define stringFileDescription "GoldSrc DSP VST3 (64Bit)"
#else
#define stringFileDescription "GoldSrc DSP VST3"
#endif
#define stringCompanyWeb ""
#define stringCompanyEmail ""
#define stringCompanyName "TheEVolk & JPEG"
#define stringLegalCopyright "GPL-3.0-or-later"
#define stringLegalTrademarks "VST is a trademark of Steinberg Media Technologies GmbH"
