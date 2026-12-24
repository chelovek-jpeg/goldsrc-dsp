#include "clapproduct.h"

#include <cstring>

#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"

#include "claploop.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace hldsp {
namespace clapwrap {

namespace {

Product* owner(const clap_plugin_t* plugin) { return Product::self(plugin); }

// The one windowing API this build embeds into, and the platform type the same window is handed to the
// editor with. Named once here so set_parent and show cannot drift apart.
// Not constexpr: the SDK spells these as a plain namespace-scope const pointer (iplugview.h:62), which is
// not readable in a constant expression.
#if defined(_WIN32)
constexpr const char* kWindowApi = CLAP_WINDOW_API_WIN32;
const FIDString kEmbedType = kPlatformTypeHWND;
#else
// X11 and not Wayland: CLAP's own gui extension says embedding is not supported on Wayland yet
// (gui.h:68), and this view is only ever embedded - a floating window is not offered.
constexpr const char* kWindowApi = CLAP_WINDOW_API_X11;
const FIDString kEmbedType = kPlatformTypeX11EmbedWindowID;
#endif

// The floor of the editor's own size band, asked through the public constraint rather than from the frame:
// a rect too small for the skin is snapped up to the minimum, and that minimum is the size the skin was
// drawn for. This only answers once the frame exists: VST3Editor fills minSize and maxSize inside open()
// (vst3editor.cpp:2073) and the constraint clamps onto the unset pair otherwise, collapsing every rect to
// 0x0 - which the empty test below is for, so a host is never handed a zero size as if the skin asked for it.
bool drawn_size(IPlugView* view, ViewRect* out)
{
    *out = ViewRect(0, 0, 1, 1);
    return view->checkSizeConstraint(out) == kResultTrue && out->getWidth() > 0 &&
           out->getHeight() > 0;
}

// --- clap_plugin_gui_t trampolines -------------------------------------------------------------

bool CLAP_ABI tr_api_supported(const clap_plugin_t* self, const char* api, bool floating)
{
    return owner(self)->gui_api_supported(api, floating);
}

bool CLAP_ABI tr_preferred_api(const clap_plugin_t* self, const char** api, bool* floating)
{
    return api != nullptr && floating != nullptr && owner(self)->gui_preferred_api(api, floating);
}

bool CLAP_ABI tr_create(const clap_plugin_t* self, const char* api, bool floating)
{
    return owner(self)->gui_create(api, floating);
}

void CLAP_ABI tr_destroy(const clap_plugin_t* self) { owner(self)->gui_destroy(); }

bool CLAP_ABI tr_set_scale(const clap_plugin_t* self, double scale)
{
    return owner(self)->gui_set_scale(scale);
}

bool CLAP_ABI tr_get_size(const clap_plugin_t* self, uint32_t* width, uint32_t* height)
{
    return width != nullptr && height != nullptr && owner(self)->gui_get_size(width, height);
}

bool CLAP_ABI tr_can_resize(const clap_plugin_t* self) { return owner(self)->gui_can_resize(); }

bool CLAP_ABI tr_resize_hints(const clap_plugin_t* self, clap_gui_resize_hints_t* hints)
{
    return hints != nullptr && owner(self)->gui_resize_hints(hints);
}

bool CLAP_ABI tr_adjust_size(const clap_plugin_t* self, uint32_t* width, uint32_t* height)
{
    return width != nullptr && height != nullptr && owner(self)->gui_adjust_size(width, height);
}

bool CLAP_ABI tr_set_size(const clap_plugin_t* self, uint32_t width, uint32_t height)
{
    return owner(self)->gui_set_size(width, height);
}

bool CLAP_ABI tr_set_parent(const clap_plugin_t* self, const clap_window_t* window)
{
    return window != nullptr && owner(self)->gui_set_parent(window);
}

bool CLAP_ABI tr_set_transient(const clap_plugin_t*, const clap_window_t*)
{
    return false; // floating windows are not offered, so the host has none to give a transient for
}

void CLAP_ABI tr_suggest_title(const clap_plugin_t*, const char*)
{
    // ditto: only a floating window would carry a title of ours
}

bool CLAP_ABI tr_show(const clap_plugin_t* self) { return owner(self)->gui_show(); }

bool CLAP_ABI tr_hide(const clap_plugin_t* self) { return owner(self)->gui_hide(); }

} // namespace

const clap_plugin_gui_t* gui_table()
{
    static const clap_plugin_gui_t table = {
        &tr_api_supported,   &tr_preferred_api, &tr_create,        &tr_destroy,
        &tr_set_scale,       &tr_get_size,      &tr_can_resize,    &tr_resize_hints,
        &tr_adjust_size,     &tr_set_size,      &tr_set_parent,    &tr_set_transient,
        &tr_suggest_title,   &tr_show,          &tr_hide};
    return &table;
}

// --- the editor ------------------------------------------------------------------------------

bool Product::gui_api_supported(const char* api, bool floating) const
{
    // A window needs a pump. On Windows the host's message loop is that pump and VSTGUIEditor::attached
    // installs it. On Linux VSTGUI instead asks the IPlugFrame for a run loop of its own
    // (vst3editor.cpp:1354) - a VST3 host answers that from its UI loop and a CLAP host has nothing to answer
    // with, so the module supplies one: see claploop.h and the FrameShim query in clapproduct.cpp.
    //
    // A floating window is refused on both, and not for want of trying: this SDK editor cannot be given one.
    // VSTGUIEditor::isPlatformTypeSupported admits only the embedding type (vstguieditor.cpp:122-146), which
    // attached then maps to kDefaultNative (lines 154-167) and Win32Frame always builds as WS_CHILD
    // (win32frame.cpp:139) - the adopt-an-existing-window mode, kHWNDTopLevel, is unreachable through it. On
    // Linux there is no top-level window to reach either: nothing in vstgui4 creates one (x11frame.cpp is the
    // XEMBED socket side alone), so a floating editor would be a window of ours to create, pump and resize,
    // over VSTGUI's private X11 connection on that side. Embedding is what ext/gui.h:16-17 asks of a plug-in.
    return api != nullptr && !floating && std::strcmp(api, kWindowApi) == 0;
}

bool Product::gui_preferred_api(const char** api, bool* floating) const
{
    if (!gui_api_supported(kWindowApi, false))
        return false;
    *api = kWindowApi; // the constant itself, as the extension requires, not a copy
    *floating = false;
    return true;
}

bool Product::gui_create(const char* api, bool floating)
{
    if (!gui_api_supported(api, floating) || view_frame_ != nullptr)
        return false;
    // The controller's own editor: the same uidesc, the same views, the same snapping. createView hands
    // over its single ownership reference, which gui_destroy gives back; nothing else in the SDK holds one.
    IPlugView* view = ctrl_->createView(ViewType::kEditor);
    if (view == nullptr)
        return false; // no editor to embed, which is what the host is told
    view_frame_ = view;
    // Nothing of the previous window carries over: attached_ is a property of the frame that was just made,
    // and a size remembered from an older one would be applied to a frame that never asked for it.
    parent_ = nullptr;
    attached_ = false;
    sized_w_ = sized_h_ = 0;
    // From here the loop has a main thread to come back to: the frame attached() opens registers its
    // descriptor and its redraw timers, and both are run from on_main_thread, which is this thread.
    run_loop_watch(host_);
    // The only host-side object the editor is told about. It answers resizeView, which VSTGUIEditor calls
    // right after it opens its frame and again whenever the skin changes size on its own, and on Linux it is
    // also where that editor goes looking for a run loop.
    view_frame_->setFrame(&frame_);
    return true;
}

void Product::gui_destroy()
{
    if (view_frame_ == nullptr)
        return;
    // Only a frame that was actually opened is closed: removed() runs VST3Editor::close, and that stops the
    // idle handler open() started, which nothing else here begins.
    if (attached_)
    {
        view_frame_->removed();
        attached_ = false;
    }
    view_frame_->setFrame(nullptr);
    view_frame_->release();
    view_frame_ = nullptr;
    parent_ = nullptr;
    sized_w_ = sized_h_ = 0;
    // No editor of this instance left for the loop to run, so no reason to keep waking its host.
    run_loop_unwatch(host_);
}

// The editor is opened once, and the size the host and the skin agreed on is the size it opens at.
//
// Both halves belong to this shim rather than to the SDK. VST3Editor::open has no guard: every attached()
// runs frame = new CFrame (CRect (0, 0, 0, 0), this) (vst3editor.cpp:1307), so a second call abandons the
// window the first one made - and CPluginView::attached reports kResultOk whatever happened
// (pluginview.cpp:43), so nothing about that reaches the host. And CLAP hands the size over before the
// window exists (ext/gui.h steps 9 to 11) with no call after set_parent to deliver it: IPlugView::onSize,
// which is how a VST3 host sizes an editor, has no counterpart in this format, while open() sizes the frame
// from the uidescription's own design size alone (vst3editor.cpp:2079). So the agreed size is applied here,
// or it is never applied at all and the window that opens is the wrong one.
bool Product::gui_embed()
{
    if (view_frame_ == nullptr || parent_ == nullptr)
        return false;
    if (!attached_)
    {
        // Whether a window exists is not what this call reports: VSTGUIEditor::attached returns
        // EditorView::attached - CPluginView::attached, kResultOk unconditionally (pluginview.cpp:43-48) -
        // and only sets the view's rect on the success branch of open() (vstguieditor.cpp:169-176), which
        // CPluginView::getSize reads back out of that same member (pluginview.cpp:69-77). The rect is
        // therefore the read-out. An empty one means VST3Editor::open abandoned its frame in
        // enableEditing(false), which is what a skin template that never parsed produces, since that is
        // where the view is made (vst3editor.cpp:2053, failure exit at 2155, frame dropped at 1330-1334).
        const tresult res = view_frame_->attached(parent_, kEmbedType);
        ViewRect opened = {};
        view_frame_->getSize(&opened);
        if (res != kResultTrue || opened.getWidth() <= 0 || opened.getHeight() <= 0)
        {
            view_frame_->removed();
            return false;
        }
        attached_ = true;
        if (sized_w_ == 0 || sized_h_ == 0)
        {
            // The host never named a size, so the design size the frame opened at is the agreed one.
            sized_w_ = static_cast<uint32_t>(opened.getWidth());
            sized_h_ = static_cast<uint32_t>(opened.getHeight());
        }
        else if (sized_w_ != static_cast<uint32_t>(opened.getWidth()) ||
                 sized_h_ != static_cast<uint32_t>(opened.getHeight()))
        {
            ViewRect rect(0, 0, static_cast<int32>(sized_w_), static_cast<int32>(sized_h_));
            view_frame_->onSize(&rect); // already inside the band, it was constrained when it was stored
        }
    }
    return true;
}

bool Product::gui_set_scale(double scale_factor)
{
    if (view_frame_ == nullptr || scale_factor <= 0.)
        return false;
    // The one DPI channel a CLAP host has, and the same number the VST3 build is handed: this is exactly the
    // interface VST3Editor implements (vst3editor.cpp:588), and every size and zoom of this skin is measured
    // against it (HLRoomEditor::snap reads getContentScaleFactor). Refusing it would leave the editor drawn at
    // 100% inside a window the host sized for 150%.
    FUnknownPtr<IPlugViewContentScaleSupport> support(view_frame_);
    if (!support)
        return false;
    if (support->setContentScaleFactor(
            static_cast<IPlugViewContentScaleSupport::ScaleFactor>(scale_factor)) != kResultTrue)
        return false;
    // The band moved with the factor, and CLAP has no resizeView -> onSize round trip for the host to make
    // once it has a window: get_size and set_size are the only size traffic this format has, both of which
    // come after this call (ext/gui.h steps 7 to 10).
    ViewRect rect = {};
    if (view_frame_->getSize(&rect) == kResultTrue)
        gui_set_size(static_cast<uint32_t>(rect.getWidth()), static_cast<uint32_t>(rect.getHeight()));
    return true;
}

bool Product::gui_get_size(uint32_t* width, uint32_t* height)
{
    if (view_frame_ == nullptr)
        return false;
    ViewRect rect = {};
    const bool measured =
        view_frame_->getSize(&rect) == kResultTrue && rect.getWidth() > 0 && rect.getHeight() > 0;
    if (!measured)
    {
        // Asked before set_parent, which is the order the extension documents (steps 10 then 11): there is
        // no window to measure yet, so the skin's own band is reported.
        if (!drawn_size(view_frame_, &rect))
            return false;
    }
    *width = static_cast<uint32_t>(rect.getWidth());
    *height = static_cast<uint32_t>(rect.getHeight());
    // The host builds its window around this number, so it is also the size the frame gets opened at.
    sized_w_ = *width;
    sized_h_ = *height;
    return true;
}

bool Product::gui_can_resize() const
{
    if (view_frame_ == nullptr)
        return false;
    return view_frame_->canResize() == kResultTrue;
}

bool Product::gui_resize_hints(clap_gui_resize_hints_t* hints) const
{
    if (view_frame_ == nullptr)
        return false;
    ViewRect base;
    if (!drawn_size(view_frame_, &base))
        return false;
    // The height is always the width times the drawn ratio (HLRoomEditor::snap), so the ratio to preserve
    // is the floor's own; both directions resize because one drag does both.
    *hints = {};
    hints->can_resize_horizontally = true;
    hints->can_resize_vertically = true;
    hints->preserve_aspect_ratio = true;
    hints->aspect_ratio_width = static_cast<uint32_t>(base.getWidth());
    hints->aspect_ratio_height = static_cast<uint32_t>(base.getHeight());
    return true;
}

bool Product::gui_adjust_size(uint32_t* width, uint32_t* height) const
{
    if (view_frame_ == nullptr)
        return false;
    ViewRect rect(0, 0, static_cast<int32>(*width), static_cast<int32>(*height));
    if (view_frame_->checkSizeConstraint(&rect) != kResultTrue)
        return false;
    if (rect.getWidth() <= 0 || rect.getHeight() <= 0)
    {
        // The constraint is only meaningful once the frame exists: VST3Editor fills minSize and maxSize
        // inside open() (vst3editor.cpp:2073) and checkSizeConstraint clamps onto that pair otherwise, so
        // before set_parent it collapses every rect to 0x0. Handing 0x0 back would be worse than not
        // constraining, because a host that validates sizing honours what it is given.
        return true;
    }
    *width = static_cast<uint32_t>(rect.getWidth());
    *height = static_cast<uint32_t>(rect.getHeight());
    return true;
}

bool Product::gui_set_size(uint32_t width, uint32_t height)
{
    if (view_frame_ == nullptr || width == 0 || height == 0)
        return false; // no size was named, so none can be applied
    // Constrained before it is applied, so a host that restores a size from an older session cannot put the
    // skin outside its own band; onSize is what sizes the frame and picks the zoom.
    ViewRect rect(0, 0, static_cast<int32>(width), static_cast<int32>(height));
    if (view_frame_->checkSizeConstraint(&rect) != kResultTrue)
    {
        return false;
    }
    if (rect.getWidth() <= 0 || rect.getHeight() <= 0)
        rect = ViewRect(0, 0, static_cast<int32>(width), static_cast<int32>(height)); // see gui_adjust_size
    sized_w_ = static_cast<uint32_t>(rect.getWidth());
    sized_h_ = static_cast<uint32_t>(rect.getHeight());
    if (!attached_)
        return true; // step 9 of the extension, ahead of any window: kept for gui_embed to apply
    return view_frame_->onSize(&rect) == kResultTrue;
}

bool Product::gui_set_parent(const clap_window_t* window)
{
    if (window == nullptr)
        return false;
    if (view_frame_ == nullptr || window->api == nullptr ||
        std::strcmp(window->api, kWindowApi) != 0)
        return false;
#if defined(_WIN32)
    if (window->win32 == nullptr)
        return false;
    void* parent = window->win32;
#else
    // An X11 window is a number, and zero is no window at all.
    if (window->x11 == 0)
        return false;
    // The number travels as the pointer value, because that is how the toolkit reads it back:
    // linuxfactory.cpp:130 does reinterpret_cast<XID> (parent).
    void* parent = reinterpret_cast<void*>(static_cast<uintptr_t>(window->x11));
#endif
    if (attached_ && parent != parent_)
    {
        // The host moved the editor into another of its own windows, which is what docking and undocking
        // do. The frame VSTGUI made is a child of the window it was opened on and cannot be carried over,
        // so this one is closed and gui_embed opens another on the new parent.
        view_frame_->removed();
        attached_ = false;
    }
    parent_ = parent;
    return gui_embed();
}

bool Product::gui_show()
{
    if (view_frame_ == nullptr)
        return false;
    if (parent_ == nullptr)
    {
        return false; // nothing was ever embedded, so there is nothing to bring back
    }
    return gui_embed();
}

bool Product::gui_hide()
{
    if (view_frame_ == nullptr)
        return false;
    if (!attached_)
        return true; // no window of ours is open, which is all hide asks for
    // removed() closes the window but keeps the editor, so show() re-attaches it to the same parent; the
    // parent is left recorded here because CLAP does not repeat set_parent() after a hide.
    attached_ = false;
    return view_frame_->removed() == kResultTrue;
}

void Product::gui_request_resize(Steinberg::int32 width, Steinberg::int32 height)
{
    // The view has already sized itself by the time resizeView is called; this only asks the host to give
    // its window the same client area. A host without CLAP_EXT_GUI has no window of ours to resize.
    if (host_gui_ == nullptr || width <= 0 || height <= 0)
        return;
    host_gui_->request_resize(host_, static_cast<uint32_t>(width), static_cast<uint32_t>(height));
}

} // namespace clapwrap
} // namespace hldsp
