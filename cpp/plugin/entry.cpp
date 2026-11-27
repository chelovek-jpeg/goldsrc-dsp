#include "../resource/version.h"

#include "hldspcontroller.h"
#include "hldspids.h"
#include "hldspprocessor.h"

#include "public.sdk/source/main/pluginfactory_constexpr.h"

#define stringPluginName "GoldSrc DSP"

BEGIN_FACTORY_DEF(stringCompanyName, stringCompanyWeb, stringCompanyEmail, 2)

DEF_CLASS(hldsp::kHLRoomProcessorUID, Steinberg::PClassInfo::kManyInstances, kVstAudioEffectClass,
          stringPluginName, Steinberg::Vst::kDistributable, "Fx|Reverb", FULL_VERSION_STR,
          kVstVersionString, hldsp::HLRoomProcessor::createInstance, nullptr)

DEF_CLASS(hldsp::kHLRoomControllerUID, Steinberg::PClassInfo::kManyInstances,
          kVstComponentControllerClass, stringPluginName " Controller", 0, "", FULL_VERSION_STR,
          kVstVersionString, hldsp::HLRoomController::createInstance, nullptr)

END_FACTORY
