#include "hldspcontroller.h"

#include <array>
#include <cmath>
#include <string_view>

#include "base/source/fstring.h"

#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/cbitmapfilter.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/cview.h"
#include "vstgui/lib/controls/cknob.h"
#include "vstgui/lib/controls/ccontrol.h"
#include "vstgui/lib/controls/cparamdisplay.h"
#include "vstgui/lib/events.h"
#include "vstgui/uidescription/iuidescription.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#ifndef NOMINMAX
#define NOMINMAX 1 // otherwise <windows.h> defines min/max macros over the headers included after it
#endif
#include <windows.h> // ShowCursor, named below
#endif

#if defined(__linux__)
#include "public.sdk/source/vst/vstgui_linux_runloop_support.h"
#include "vstgui/lib/platform/linux/linuxfactory.h"
#endif

#include "../factory_tables.h"
#include "../params.h"
#include "hldspids.h"
#include "statestream.h"

using namespace Steinberg;

namespace hldsp {
namespace {

// One popup row: a StringListParameter with compiled-in labels. The editor rows paint from these
// parameters, and StringListParameter::toString indexes its strings, so the lists are never empty.
void add_popup(Vst::ParameterContainer& params, const char* title, Vst::ParamID tag,
               const char* const* names, int count)
{
    String name;
    name.fromUTF8(title);
    Vst::String128 title16;
    strncpy16(title16, name.text(), str16BufferSize(Vst::String128));
    Vst::StringListParameter* param = new Vst::StringListParameter(title16, tag);
    for (int i = 0; i < count; i++)
    {
        String label;
        label.fromUTF8(names[i]);
        Vst::String128 item;
        strncpy16(item, label.text(), str16BufferSize(Vst::String128));
        param->appendString(item);
    }
    params.addParameter(param);
}

Vst::ParamValue item_normalized(int index, int count)
{
    return static_cast<Vst::ParamValue>(static_cast<double>(index) / static_cast<double>(count - 1));
}

// A two-state switch: one step interval over 0..1 is what makes the editor paint a CCheckBox.
void add_switch(Vst::ParameterContainer& params, const char* title, Vst::ParamID tag,
                Vst::ParamValue default_value)
{
    String name;
    name.fromUTF8(title);
    Vst::String128 title16;
    strncpy16(title16, name.text(), str16BufferSize(Vst::String128));
    params.addParameter(new Vst::RangeParameter(
        title16, tag, nullptr, 0.0, 1.0, default_value, 1.0, Vst::ParameterInfo::kCanAutomate));
}

// Resizing the window scales the whole view tree instead of re-laying it out: CFrame::setZoom
// multiplies one uniform transform, so knobs, fonts and the picture grow together with it.
// iplugview.h gives the window size to the host: it asks checkSizeConstraint while the user drags and
// only then calls onSize. AspectRatioVST3Editor ignores that and lets setZoom resize our HWND from its
// own logical size, so a host that keeps the window where it is gets an oversized, clipped child
// window. Here one snapped rect drives both: its width picks the scale, its size fits the frame, so
// neither side can leave the band.
class HLRoomEditor final : public VSTGUI::VST3Editor
{
public:
    using VST3Editor::VST3Editor;

protected:
    // One path for both entry points. minSize is the size the editor was drawn for and the floor,
    // maxSize the ceiling - read out of the uidesc, so the template stays the only place the window
    // size is written down. The template speaks logical points, the host's rect physical pixels
    // (iplugview.h "Coordinates"), so the band is scaled by the DPI factor before anything is
    // compared; the height always follows the drawn ratio, and the return value is the uniform scale
    // that rect means.
    double snap(Steinberg::ViewRect* rect) const
    {
        VSTGUI::CPoint lo, hi;
        getEditorSizeConstrains(lo, hi);
        const double dpi = getContentScaleFactor();
        double width = static_cast<double>(rect->getWidth());
        if (width < lo.x * dpi)
            width = lo.x * dpi;
        else if (width > hi.x * dpi)
            width = hi.x * dpi;
        rect->right = rect->left + static_cast<Steinberg::int32>(std::llround(width));
        rect->bottom = rect->top + static_cast<Steinberg::int32>(std::llround(width * lo.y / lo.x));
        return width / (lo.x * dpi);
    }

    // The turn style is the SDK's host hand-off, not a setting of ours: VSTGUIEditor::getKnobMode
    // (vstguieditor.cpp:216) maps EditController::hostKnobMode, whose static default is kCircularMode
    // (vsteditcontroller.cpp:27) - "circular with jump to clicked position" - and CKnobBase then takes the
    // value from the pointer's angle (cknob.cpp:212). Only a VST3 host implementing
    // IEditController2::setKnobMode can move that default, and a CLAP host has no such call at all, so the
    // same skin would answer differently per format. One style everywhere: press and pull up/down, the value
    // follows the distance (cknob.cpp:194).
    VSTGUI_INT32 getKnobMode() const override { return VSTGUI::kLinearMode; }

    // During a knob drag the pointer is hidden. In this turn style the value follows the distance the mouse
    // travelled (cknob.cpp:194), so the arrow on screen only marks the angle the value left behind - the
    // thing that makes a drag feel like it is chasing the cursor. Nothing is ever moved: when the button is
    // released the pointer shows again where the hardware says it is.
    //
    // CControl::beginEdit is the press and endEdit the release - cknob.cpp:107, 156, and 174 for a cancel -
    // and VST3Editor is the listener of every parameter-bound control of the skin, so both arrive here with
    // the control itself, which is also how a slider or a switch is excluded: those are dragged to a place,
    // and there the pointer has to stay visible. The button test is what keeps the wheel out of it: one
    // wheel tick opens an edit that a half-second timer closes (ccontrol.cpp:369-378), and hiding the pointer
    // around that would blink it.
    void controlBeginEdit(VSTGUI::CControl* control) override
    {
        VST3Editor::controlBeginEdit(control);
        VSTGUI::CFrame* frame = getFrame();
        if (pointer_hidden_ || frame == nullptr ||
            dynamic_cast<const VSTGUI::CKnobBase*>(control) == nullptr ||
            (frame->getCurrentMouseButtons() & VSTGUI::kLButton) == 0)
            return;
        set_pointer_visible(false);
        pointer_hidden_ = true;
    }

    void controlEndEdit(VSTGUI::CControl* control) override
    {
        VST3Editor::controlEndEdit(control);
        release_pointer(); // any end is enough to undo the one hiding, and it must never be left running
    }

    ~HLRoomEditor() override { release_pointer(); }

    Steinberg::tresult PLUGIN_API checkSizeConstraint(Steinberg::ViewRect* rect) override
    {
        snap(rect);
        // Not the base VST3Editor::checkSizeConstraint: it multiplies the same min/max by the scale
        // already installed, so every step would widen the band instead of being checked against it.
        return Steinberg::kResultTrue;
    }

    Steinberg::tresult PLUGIN_API onSize(Steinberg::ViewRect* newSize) override
    {
        // The base sizes the frame from this rect and echoes it back through beforeSizeChange ->
        // IPlugFrame::resizeView, so it has to receive the snapped one. Handing it the raw drag rect
        // at the floor makes the plugin ask for a sub-minimum size while the host snaps to its
        // minimum, on every mouse move - a fight that reads as flickering. Snapped, both sides meet
        // at the limit and CFrame::setSize stops the echo by finding the size unchanged.
        Steinberg::ViewRect snapped = *newSize;
        setZoomFactor(snap(&snapped));
        return VST3Editor::onSize(&snapped);
    }

#if defined(__linux__)
    // Building the X11 frame is what opens the toolkit's XCB connection, and the constructor asks for the
    // run loop in the wrong order: x11frame.cpp:646 calls RunLoop::init(), and only line 650 would put the
    // loop of the config into the platform factory - and inside that init, x11platform.cpp:131 registers the
    // descriptor through LinuxFactory::getRunLoop() with no guard. The config always has a loop (line 1354
    // of vst3editor.cpp wraps the plug frame unconditionally), so the gate above it never skips the init. The
    // factory therefore has to hold a loop before the frame exists.
    //
    // For a VST3 load the SDK fills it from the host context alone (vstguieditor.cpp:56 -> the same helper
    // used below), and that helper gives up quietly when the context does not answer Steinberg::Linux::IRunLoop
    // (vstgui_linux_runloop_support.cpp:147). A host that answers the question only on its IPlugFrame, which
    // is where VSTGUI's own per-frame adapter asks it, then reaches the deref and takes the whole process
    // down - REAPER/Linux, issue #4. Asking here, one call before the base opens anything, costs the frame
    // nothing: it is the same object vst3editor.cpp:1354 wraps.
    //
    // Refusing is the second half. Without a loop the frame has no way to be pumped at all, so the choice is
    // between a view that never repaints, a crash, and no view: kResultFalse from attached is the route an
    // unsupported platform type already takes (vstguieditor.cpp:150), and a host answers it with its generic
    // panel, where the plug-in still loads and still sounds the same.
    Steinberg::tresult PLUGIN_API attached(void* parent, Steinberg::FIDString type) override
    {
        const auto* factory = VSTGUI::getPlatformFactory().asLinuxFactory();
        if (factory != nullptr)
        {
            if (factory->getRunLoop() == nullptr)
                Steinberg::Linux::setupVSTGUIRunloop(plugFrame);
            if (factory->getRunLoop() == nullptr)
                return Steinberg::kResultFalse;
        }
        return VST3Editor::attached(parent, type);
    }
#endif

private:
    // One decrement and one increment per drag. The display count belongs to the thread, and while the
    // editor is open that is the host's UI thread too, so forcing the count to a value - the usual loop of
    // ShowCursor calls until it goes negative - would take the pointer away from the host as well.
    static void set_pointer_visible(bool visible)
    {
#if defined(_WIN32)
        ShowCursor(visible ? TRUE : FALSE);
#else
        // VSTGUI cannot hide a pointer on X11: IPlatformFrame::setMouseCursor takes only the eleven
        // CCursorType values (iplatformframe.h:37, vstguifwd.h:49-82), and a type a back end does not map
        // resolves to the arrow (win32frame.cpp:438-440, x11platform.cpp:482). A blank cursor would have to
        // be set on the socket window VSTGUI creates for the frame, and no handle to it is public.
        (void)visible;
#endif
    }

    void release_pointer()
    {
        if (!pointer_hidden_)
            return;
        pointer_hidden_ = false;
        set_pointer_visible(true);
    }

    bool pointer_hidden_ = false;
};

// One arrow of the pager row: a click zone this wide with a triangle of this half-height inside it.
constexpr double kArrowBox = 20.;
constexpr double kArrowHalf = 8.;

// What the picture view always shows is "full2": the window filled with a strongly blurred copy of the
// picture, the sharp picture in its slot, and the panels and the popup rows translucent black under it,
// which is what keeps a wallpaper readable through them. That black is the uidesc's own FrameFill and
// FieldFill at 0x4c alpha - 30% opaque, the 70% transparency asked for.
//
// The pictures ship inside the bundle: <bitmaps> in the uidesc binds each name below to its file in
// Contents/Resources, and the description decodes one the first time its row is drawn and keeps it. The
// row's own number picks the picture, so 00 is the row that leaves the room off and 01 is "01: Generic".
constexpr const char* kPresetPictures[] = {
    "p00",  "p01",  "p02",  "p03",  "p04",  "p05",  "p06",  "p07",  "p08",  "p09",
    "p10",  "p11",  "p12",  "p13",  "p14",  "p15",  "p16",  "p17",  "p18",  "p19",
    "p20",  "p21",  "p22",  "p23",  "p24",  "p25",  "p26",  "p27",  "p28",
};
constexpr int kPresetPictureCount = static_cast<int>(sizeof(kPresetPictures) / sizeof(kPresetPictures[0]));
static_assert(kPresetPictureCount == static_cast<int>(FACTORY_PRESET_NAMES.size()),
              "one picture per preset row");

// How far VSTGUI's box blur reaches into the art, in its pixels. The filter halves the value and the
// algorithm averages 2*r+1 of them per axis, so this is a 97-pixel box - far past a downsampling artefact
// and into the smear a wallpaper background is read as.
constexpr int32_t kBlurRadius = 96;

// The window is the blurred copy of the picture, so the sharp preview is the one rect the skin no longer
// declares for this view: the 136,8 320x240 slot the uidesc used to give it, kept here as where the row's
// picture sits.
const VSTGUI::CRect kSlot(136., 8., 456., 248.);

// The pictures are of whatever size they were saved at, and no bitmap route of VSTGUI can shrink one for
// us: CBitmap::draw clips the bitmap to the destination rect, and D2D's fillRectWithBitmap builds an image
// brush whose transform is only a translate - both show the art's top-left corner at any smaller window.
// The fit has to come from the draw context transform, because D2D's DrawBitmap maps the whole bitmap onto
// the destination rect in the transform space it is given. So the art is drawn at its own size under a
// transform that carries the per-axis source->rect scale, and the slot and the window then each hold one
// resampled picture at every window size.
class HLBackgroundView final : public VSTGUI::CControl
{
public:
    HLBackgroundView(const VSTGUI::CRect& size, const VSTGUI::IUIDescription* description)
        : VSTGUI::CControl(size), description_(description)
    {
    }
    HLBackgroundView(const HLBackgroundView& other)
        : VSTGUI::CControl(other), description_(other.description_)
    {
    }

    // CBaseObject answers newCopy with "no copy", so a control that can be copied says it by hand. The
    // CLASS_METHODS macro for it names CBaseObject unqualified, which only resolves inside namespace VSTGUI.
    VSTGUI::CBaseObject* newCopy() const override { return new HLBackgroundView(*this); }

    void draw(VSTGUI::CDrawContext* context) override
    {
        // The editor's parameter listener holds this control because of its preset tag, so the value here is
        // the row the popup shows - picked in the popup, stepped by the pager row or moved by the host - and
        // the picture is that row's, looked up by name rather than loaded from anywhere.
        const int row = game_index(getValueNormalized(), kPresetPictureCount);
        VSTGUI::CBitmap* art = description_->getBitmap(kPresetPictures[row]);
        if (art)
        {
            // This view's rect is the whole window, so the blurred copy is what every panel sits on and the
            // sharp picture only ever goes back into its slot. The panels and the popup rows are translucent
            // black in the uidesc's own colour table, so no tint has to be applied from here.
            ensure_blurred(row, art);
            fit(blurred_ ? blurred_.get() : art, getViewSize(), context);
            if (blurred_)
                fit(art, kSlot, context);
        }
        setDirty(false);
    }

private:
    // The one resampling route this VSTGUI offers: the transform carries the per-axis source->rect scale,
    // because D2D's DrawBitmap maps the whole bitmap onto the destination rect in the transform space it is
    // given, while every bitmap attribute and fillRectWithBitmap only clips.
    void fit(VSTGUI::CBitmap* art, const VSTGUI::CRect& rect, VSTGUI::CDrawContext* context) const
    {
        const VSTGUI::CRect source(0, 0, art->getWidth(), art->getHeight());
        // A bitmap whose file did not load is still non-null, and its size would be 0 -> 0 division.
        if (source.getWidth() <= 0. || source.getHeight() <= 0.)
            return;
        // Built in one go rather than with translate()+scale(): CGraphicsTransform's mutating scale also
        // multiplies an already set translation, and the frame's zoom is composed with this as current * fit,
        // so fit has to map art pixels straight onto the rect's own coordinates.
        const VSTGUI::CGraphicsTransform scale(
            rect.getWidth() / source.getWidth(), 0., 0., rect.getHeight() / source.getHeight(), rect.left,
            rect.top);
        {
            VSTGUI::CDrawContext::Transform scoped(*context, scale);
            // CBitmap::draw keeps its clipping to the destination rect harmless here: the clip is read back
            // through the inverse of the active transform, so it arrives in art pixels.
            art->draw(context, source);
        }
    }

    // VSTGUI's own box blur, the filter CShadowViewContainer uses for its shadow, built once per preset row.
    // run(false) rather than run(true): replacing the input would blur the art in place, and the sharp
    // picture in the middle needs it intact.
    void ensure_blurred(int row, VSTGUI::CBitmap* art)
    {
        if (blurred_ && blurred_row_ == row)
            return;
        blurred_ = nullptr;
        blurred_row_ = row;
        VSTGUI::SharedPointer<VSTGUI::BitmapFilter::IFilter> filter(
            VSTGUI::BitmapFilter::Factory::getInstance().createFilter(
                VSTGUI::BitmapFilter::Standard::kBoxBlur));
        if (!filter)
            return;
        filter->setProperty(VSTGUI::BitmapFilter::Standard::Property::kInputBitmap, art);
        filter->setProperty(VSTGUI::BitmapFilter::Standard::Property::kRadius, kBlurRadius);
        if (!filter->run(false))
            return;
        const VSTGUI::BitmapFilter::Property& out =
            filter->getProperty(VSTGUI::BitmapFilter::Standard::Property::kOutputBitmap);
        if (out.getType() != VSTGUI::BitmapFilter::Property::kObject)
            return;
        // The filter's property holds the only other reference to it and drops it when the filter dies here,
        // so this assignment has to take its own.
        blurred_ = dynamic_cast<VSTGUI::CBitmap*>(out.getObject());
    }

    const VSTGUI::IUIDescription* description_;
    // The blurred copy of the picture of blurred_row_, built on the first paint that asks for it.
    VSTGUI::SharedPointer<VSTGUI::CBitmap> blurred_;
    int blurred_row_ = -1;
};

// The two arrows under the preset row step through the compiled-in rows, wrapping at both ends. It is a
// CControl carrying the preset tag rather than a plain view, and that is the whole reason: the editor's
// parameter listener holds every control of one tag, so a click here pushes the value
// through the controller and the listener writes the row it lands on back into the popup above, while a pick
// in the popup - or a move by the host - moves this row with it. It keeps no preset number of its own, and
// the picture view hangs off the same listener for the same reason.
class HLPresetPagerView final : public VSTGUI::CControl
{
public:
    explicit HLPresetPagerView(const VSTGUI::CRect& size)
        : VSTGUI::CControl(size)
    {
    }
    HLPresetPagerView(const HLPresetPagerView& other)
        : VSTGUI::CControl(other)
    {
    }

    // CBaseObject answers newCopy with "no copy", so a control that can be copied says it by hand. The
    // CLASS_METHODS macro for it names CBaseObject unqualified, which only resolves inside namespace VSTGUI.
    VSTGUI::CBaseObject* newCopy() const override { return new HLPresetPagerView(*this); }

    void draw(VSTGUI::CDrawContext* context) override
    {
        const VSTGUI::CRect row = getViewSize();
        const double middle = (row.top + row.bottom) / 2.;
        const double inset = 4.;
        context->setDrawMode(VSTGUI::kAntiAliasing);
        context->setLineWidth(1.);
        context->setFrameColor(VSTGUI::CColor(0, 0, 0, 210));
        context->setFillColor(VSTGUI::CColor(255, 255, 255, 235));
        const VSTGUI::PointList left{{row.left + inset + kArrowHalf + 2., middle - kArrowHalf},
                                     {row.left + inset + kArrowHalf + 2., middle + kArrowHalf},
                                     {row.left + inset, middle}};
        const VSTGUI::PointList right{{row.right - inset - kArrowHalf - 2., middle - kArrowHalf},
                                      {row.right - inset - kArrowHalf - 2., middle + kArrowHalf},
                                      {row.right - inset, middle}};
        context->drawPolygon(left, VSTGUI::kDrawFilledAndStroked);
        context->drawPolygon(right, VSTGUI::kDrawFilledAndStroked);
        setDirty(false);
    }

    void onMouseDownEvent(VSTGUI::MouseDownEvent& event) override
    {
        if (!event.buttonState.isLeft())
            return;
        // The point arrives in the container's own points, the space this row's rect was built in.
        const VSTGUI::CRect row = getViewSize();
        const VSTGUI::CPoint where = event.mousePosition;
        if (!row.pointInside(where))
            return;
        int delta = 0;
        if (where.x < row.left + kArrowBox)
            delta = -1;
        else if (where.x >= row.right - kArrowBox)
            delta = 1;
        // The strip between the arrows is nobody's: leaving the event alone lets it reach the row beneath.
        if (delta == 0)
            return;
        event.consumed = true;
        const int count = static_cast<int>(FACTORY_PRESET_NAMES.size());
        const int current = game_index(getValueNormalized(), count);
        setValueNormalized(static_cast<float>(
            item_normalized((current + delta + count) % count, count)));
        // The editor only hands a control's value on while that control is editing.
        beginEdit();
        valueChanged();
        endEdit();
    }
};

} // namespace

tresult PLUGIN_API HLRoomController::initialize(FUnknown* context)
{
    tresult result = EditController::initialize(context);
    if (result == kResultTrue)
    {
        for (int i = 0; i < kParamCount; i++)
        {
            String name;
            name.fromUTF8(param_name(i));
            Vst::String128 title;
            strncpy16(title, name.text(), str16BufferSize(Vst::String128));
            // A RangeParameter carries the plain room_* range, so both the host's generic UI and
            // our value labels print plain numbers instead of 0..1.
            const bool flag = param_is_flag(i);
            Vst::Parameter* param = parameters.addParameter(new Vst::RangeParameter(
                title, i, nullptr, param_min(i), param_max(i), param_default(i), flag ? 1.0 : 0.0,
                Vst::ParameterInfo::kCanAutomate));
            // The Rust editor prints three decimals; a switch has two states to print.
            if (!flag)
                param->setPrecision(3);
        }

        add_popup(parameters, "Preset", kPresetTag, FACTORY_PRESET_NAMES.data(),
                  static_cast<int>(FACTORY_PRESET_NAMES.size()));

        add_popup(parameters, "sample rate", kSampleRateTag, kSampleRateNames, kSampleRateCount);
        add_popup(parameters, "channels", kGameMonoTag, kGameMonoNames, kGameMonoCount);
        add_popup(parameters, "bit depth", kBitDepthTag, kBitDepthNames, kBitDepthCount);

        // HL Alpha is the engine's dsp_coeff_table cvar; dither is the TPDF draw on the depth grid,
        // and clearing it leaves the bare grid, the way SoX's -D does. Cleared is how it starts.
        add_switch(parameters, "HL Alpha", kAlphaTag, 0.0);
        add_switch(parameters, "dither", kDitherTag, 0.0);
    }
    return result;
}

IPlugView* PLUGIN_API HLRoomController::createView(FIDString name)
{
    if (std::string_view(name) == Vst::ViewType::kEditor)
        return new HLRoomEditor(this, "view", "hldsp.uidesc");
    return nullptr;
}

VSTGUI::CView* HLRoomController::createCustomView(VSTGUI::UTF8StringPtr name,
                                                 const VSTGUI::UIAttributes& attributes,
                                                 const VSTGUI::IUIDescription* description,
                                                 VSTGUI::VST3Editor* editor)
{
    // Only the view has to be ours: the base creator still applies origin, size and the control tag, and the
    // control part of it is what puts this editor up as the view's listener. That is how the parameter
    // listener of the preset tag finds both rows and writes the row it holds into each of them - the picture
    // view resolves that row's name in the uidesc's <bitmaps> table, and the window-sized rect the blurred
    // wallpaper is drawn into stays declared in the file rather than taken at runtime.
    if (std::string_view(name) == "hl_bg")
        return new HLBackgroundView(VSTGUI::CRect(0, 0, 0, 0), description);
    if (std::string_view(name) == "hl_pager")
        return new HLPresetPagerView(VSTGUI::CRect(0, 0, 0, 0));
    return VST3EditorDelegate::createCustomView(name, attributes, description, editor);
}

tresult HLRoomController::performEdit(Vst::ParamID id, Vst::ParamValue valueNormalized)
{
    // Nothing but the moved control reaches the host: the row (a pick, a pager arrow) or the HL
    // Alpha switch. The nine room values are deliberately not published here - this host turns a
    // performEdit outside a begin/end pair into an edit of its own, so publishing them gave one pick
    // ten history entries and undo then walked through nine no-ops before the previous row. They
    // follow the row in this parameter list, and the processor reads them from the same table when
    // the host replays the row, so that single entry still restores the whole room.
    return EditController::performEdit(id, valueNormalized);
}

tresult HLRoomController::setParamNormalized(Vst::ParamID tag, Vst::ParamValue valueNormalized)
{
    // Everything that moves the row lands here: a pick in the popup, a pager arrow, and a host
    // playing an undo or an automation lane back. The nine room values follow the row in the
    // parameter list only - never through performEdit - so the knobs move with the picture, and the
    // host keeps one edit (the row) instead of ten for one pick. Where those nine values actually
    // come from on the other side is the processor's apply_row(), which reads the same table.
    if (!loading_)
    {
        if (tag == kPresetTag)
        {
            const bool moved = valueNormalized != getParamNormalized(tag);
            const tresult result = EditController::setParamNormalized(tag, valueNormalized);
            if (moved)
                set_preset_values(game_index(static_cast<float>(valueNormalized),
                                             static_cast<int>(FACTORY_PRESET_NAMES.size())));
            return result;
        }
        if (tag == kAlphaTag)
        {
            const int alpha = game_index(static_cast<float>(valueNormalized), 2);
            const tresult result = EditController::setParamNormalized(tag, valueNormalized);
            if (alpha != hl_alpha_)
            {
                // Flipping dsp_coeff_table makes the engine re-send the whole row from the new table
                // (room_typeprev = -1 plus SX_ReloadRoomFX), so the row has to be read again from
                // whichever table is now selected.
                hl_alpha_ = alpha;
                set_preset_values(game_index(static_cast<float>(getParamNormalized(kPresetTag)),
                                             static_cast<int>(FACTORY_PRESET_NAMES.size())));
            }
            return result;
        }
    }
    return EditController::setParamNormalized(tag, valueNormalized);
}

void HLRoomController::set_preset_values(int index)
{
    const RoomPreset& p =
        (hl_alpha_ != 0 ? ROOM_PRESETS_ALPHA : ROOM_PRESETS)[static_cast<size_t>(index)];
    // Plain values in parameter order, which is RoomPreset's field order. The emulation switches
    // stay put: rgsxpre rows carry only the room coefficients, like in the engine.
    const float plain[kParamCount] = {p.room_lp,        p.room_mod,     p.room_size,
                                      p.room_refl,      p.room_rvblp,   p.room_delay,
                                      p.room_feedback,  p.room_dlylp,   p.room_left};

    for (int i = 0; i < kParamCount; i++)
        EditController::setParamNormalized(i, static_cast<Vst::ParamValue>(param_normalize(i, plain[i])));
}

tresult PLUGIN_API HLRoomController::setComponentState(IBStream* state)
{
    // The component stream carries the processor's JSON state; mirror it into the controller's
    // parameter list so the host UI shows what was loaded.
    float plain[kParamCount];
    bool found[kParamCount];
    int preset = 0;
    int sample_rate = 0;
    int game_mono = 0;
    int hl_alpha = 0;
    int bit_depth = 0;
    int dither = 0;
    // The room_* values below are the saved ones, so the row's hook must not re-apply its table over
    // them: a row re-applied here would drop whatever was tweaked away from it.
    loading_ = true;
    if (!read_component_state(state, plain, found, &preset, &sample_rate, &game_mono, &hl_alpha,
                              &bit_depth, &dither))
    {
        loading_ = false;
        return kResultFalse;
    }

    for (int i = 0; i < kParamCount; i++)
    {
        if (found[i])
            setParamNormalized(i, static_cast<Vst::ParamValue>(param_normalize(i, plain[i])));
    }

    // Only the parameter moves, never set_preset_values: the room_* values above are the saved ones,
    // and a row re-applied over them would drop whatever was tweaked away from the table. The popup,
    // the pager arrows and the picture view all read this one parameter, so the row is what they show.
    setParamNormalized(kPresetTag, item_normalized(preset,
                                                   static_cast<int>(FACTORY_PRESET_NAMES.size())));

    setParamNormalized(kSampleRateTag, item_normalized(sample_rate, kSampleRateCount));
    setParamNormalized(kGameMonoTag, item_normalized(game_mono, kGameMonoCount));
    setParamNormalized(kBitDepthTag, item_normalized(bit_depth, kBitDepthCount));
    setParamNormalized(kDitherTag, dither != 0 ? 1.0 : 0.0);
    hl_alpha_ = hl_alpha != 0 ? 1 : 0;
    setParamNormalized(kAlphaTag, hl_alpha_ != 0 ? 1.0 : 0.0);
    loading_ = false;
    return kResultOk;
}

} // namespace hldsp
