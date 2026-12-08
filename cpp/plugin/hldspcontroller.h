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
    Steinberg::tresult setParamNormalized(Steinberg::Vst::ParamID tag,
                                          Steinberg::Vst::ParamValue valueNormalized) override;

private:
    // The row's nine values into the parameter list only: the editor's controls follow them, the
    // host hears nothing, so a pick stays the single edit it makes.
    void set_preset_values(int index);

    // Which rgsxpre table the preset row is read from: 0 release, 1 HL 0.52 alpha.
    int hl_alpha_ = 0;
    // setComponentState restores the saved room_* values, which outrank whatever row they were
    // tweaked away from; the row's own setParamNormalized must not re-apply the table over them.
    bool loading_ = false;
};

} // namespace hldsp
