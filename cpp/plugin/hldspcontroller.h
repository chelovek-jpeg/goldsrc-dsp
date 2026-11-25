#pragma once

#include "public.sdk/source/vst/vsteditcontroller.h"

#include "vstgui/plugin-bindings/vst3editor.h"

#include "presets.h"

#include "../params.h"

namespace hldsp {

class HLRoomController : public Steinberg::Vst::EditController, public VSTGUI::VST3EditorDelegate
{
public:
    static Steinberg::FUnknown* createInstance(void*)
    {
        return (Steinberg::Vst::IEditController*)new HLRoomController();
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) override;

    // uidesc's custom-view-name hook: VST3Editor resolves a bitmap only through CBitmap::draw, which
    // clips instead of fitting, so the picture row needs a view of our own.
    VSTGUI::CView* createCustomView(VSTGUI::UTF8StringPtr name,
                                    const VSTGUI::UIAttributes& attributes,
                                    const VSTGUI::IUIDescription* description,
                                    VSTGUI::VST3Editor* editor) override;
    Steinberg::tresult performEdit(Steinberg::Vst::ParamID id,
                                   Steinberg::Vst::ParamValue valueNormalized) override;

private:
    void apply_preset(int index);

    // Which rgsxpre table the preset row is read from: 0 release, 1 HL 0.52 alpha.
    int hl_alpha_ = 0;
};

} // namespace hldsp
