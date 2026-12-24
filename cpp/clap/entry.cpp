#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1 // for dladdr, and it has to precede every standard header to take effect
#endif

#include "clapproduct.h"

#include <cstring>
#include <string>

#include "clap/clap.h"

#include "../resource/version.h"

#include "vstgui/lib/platform/platformfactory.h"

#if defined(_WIN32)
#include <windows.h>

#include "vstgui/lib/cstring.h"
#include "vstgui/lib/platform/win32/win32factory.h"
#include "vstgui/lib/platform/win32/win32support.h"

// Defined by dllmain.cpp:28 and written by DllMain on DLL_PROCESS_ATTACH - which the loader runs for a
// .clap just as it does for a .dll, unlike the InitDll/ModuleEntry names no CLAP host ever calls.
extern void* moduleHandle;
#elif defined(__linux__)
#include <dlfcn.h>

#include "public.sdk/source/vst/vstgui_linux_runloop_support.h"
#include "vstgui/lib/platform/linux/linuxfactory.h"

#include "claploop.h"
#endif

// Declared exactly the way the SDK's own module entries declare them (dllmain.cpp:34, linuxmain.cpp:23), and
// at the same scope: these are global names with C++ linkage, so a declaration inside a namespace would be a
// different function and the definition in the sdk library would go unresolved. InitModule runs the queue
// every ModuleInitializer in the linked libraries registered on it, DeinitModule runs the terminators, and a
// VST3 host reaches them through InitDll/ModuleEntry right after it maps the file. One entry on that queue is
// what this module cannot do without: vstguieditor.cpp:43 puts VSTGUI::init there, and that is the call that
// creates the platform factory - the object use_resources_beside below asks for, and the object every control
// of the editor is built through. A CLAP host knows neither name, so the queue is ours to run.
extern bool InitModule();
extern bool DeinitModule();

namespace hldsp {
namespace clapwrap {
namespace {

const char* const kFeatures[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_REVERB,
                                 CLAP_PLUGIN_FEATURE_STEREO, nullptr};

const clap_plugin_descriptor_t kDescriptor = {
    CLAP_VERSION,
    kClapId,
    "GoldSrc DSP",
    stringCompanyName,
    "",
    "",
    "",
    FULL_VERSION_STR,
    "GoldSrc / Half-Life room reverb",
    kFeatures,
};

uint32_t CLAP_ABI get_plugin_count(const clap_plugin_factory_t*) { return 1; }

const clap_plugin_descriptor_t* CLAP_ABI get_plugin_descriptor(const clap_plugin_factory_t*,
                                                              uint32_t index)
{
    return index == 0 ? &kDescriptor : nullptr;
}

const clap_plugin_t* CLAP_ABI create_plugin(const clap_plugin_factory_t*, const clap_host_t* host,
                                            const char* plugin_id)
{
    if (plugin_id == nullptr || std::strcmp(plugin_id, kClapId) != 0)
        return nullptr;
    // Nothing but the allocation: the factory call has to be thread-safe and may not use the host's
    // callbacks, so every step that needs an extension, the two VST3 objects included, belongs to the
    // init() the host calls on the main thread right after this one.
    Product* product = new Product(host, &kDescriptor);
    return product->clap();
}

const clap_plugin_factory_t kFactory = {&get_plugin_count, &get_plugin_descriptor, &create_plugin};

// A single-file plug-in has no Contents/Resources of a bundle to be handed, which is what the VST3 build
// relies on for the skin and the pictures. VSTGUI's platform factory takes the directory instead, and the
// resources live in the folder named after this file, beside it.
//
// The directory is read off the module rather than taken from init()'s plugin_path argument. The extension
// documents that argument as "the path to the DSO" (entry.h:89-90) and guarantees nothing else about it, and
// the folder has to match the file that was actually mapped; the SDK's own Windows bundle support goes to
// the module for the same reason (vstgui_win32_bundle_support.cpp:36-39).
bool module_dir(std::string& out)
{
#if defined(_WIN32)
    wchar_t wide[8192];
    constexpr DWORD kRoom = static_cast<DWORD>(sizeof(wide) / sizeof(wide[0]));
    const DWORD len = GetModuleFileNameW(static_cast<HMODULE>(moduleHandle), wide, kRoom);
    if (len == 0 || len >= kRoom)
        return false;
    VSTGUI::UTF8StringHelper utf8(wide); // VSTGUI takes the path as UTF-8; the helper converts on demand
    out = utf8.getUTF8String();
    return true;
#elif defined(__linux__)
    // Any address inside the file names the file, and kFactory is the nearest object declared above.
    Dl_info info;
    if (dladdr(reinterpret_cast<const void*>(&kFactory), &info) == 0 || info.dli_fname == nullptr)
        return false;
    out = info.dli_fname;
    return true;
#else
    return false; // no editor is offered on this platform, so there is nothing to load
#endif
}

void use_resources_beside()
{
#if defined(_WIN32) || defined(__linux__)
    std::string dir;
    if (!module_dir(dir))
        return;
    const size_t slash = dir.find_last_of("/\\");
    if (slash == std::string::npos)
        return;
    std::string base = dir;
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > slash)
        base = base.substr(0, dot); // the extension only, the directory in front of it stays: goldsrc_dsp.clap -> <dir>/goldsrc_dsp
    base += ".clap.resources";
#if defined(_WIN32)
    const VSTGUI::Win32Factory* win32 = VSTGUI::getPlatformFactory().asWin32Factory();
    if (win32 != nullptr)
        win32->setResourceBasePath(VSTGUI::UTF8String(base.c_str()));
#else
    // The Linux factory keeps the same thing and concatenates the file name straight onto it
    // (linuxfactory.cpp:203), so the separator belongs to what it is handed. Named rather than called
    // "linux": g++ predefines that word as the constant 1, so it cannot be an identifier in C++ either.
    base += '/';
    const VSTGUI::LinuxFactory* lnx = VSTGUI::getPlatformFactory().asLinuxFactory();
    if (lnx != nullptr)
        lnx->setResourcePath(base);
#endif
#endif
}

#if defined(__linux__)
// The platform factory's run loop, which a CLAP load has to supply and a VST3 load gets for free.
//
// Building the X11 frame is what opens the toolkit's XCB connection, and it happens in this order
// (x11frame.cpp:644-651): RunLoop::init() first, and only afterwards the frame's own loop is installed into
// the factory, and then only if the factory has none. Inside that init, x11platform.cpp:131 registers the
// connection's descriptor through LinuxFactory::getRunLoop() - so the factory has to hold a loop before the
// first attached(), not during it.
//
// A VST3 module normally meets a filled factory: vstguieditor.cpp:56 hands the host context to exactly the
// helper called below. It does so only when that context answers Steinberg::Linux::IRunLoop
// (vstgui_linux_runloop_support.cpp:147), and a host that answers on its IPlugFrame instead leaves the factory
// empty up to the frame constructor - the controller asks the second question itself (hldspcontroller.cpp).
// A CLAP host hands a window and no context and no loop at all, so nothing is filled here, and the
// registerEventHandler of the first frame would be a call through a null SharedPointer.
//
// The argument is this module's own loop because the helper uses it for nothing but that query
// (vstgui_linux_runloop_support.cpp:147) and then builds its VSTGUI-side adapter over it
// (vstgui_linux_runloop_support.cpp:27), so every registration the toolkit makes - the XCB descriptor, the
// idle timer of x11timer.cpp - ends up in the same poll loop the frame's own adapter feeds. One loop, two
// interfaces, and no bridge of ours to keep alive.
void install_run_loop() { Steinberg::Linux::setupVSTGUIRunloop(&RunLoop::instance()); }
#endif

bool CLAP_ABI entry_init(const char* /*plugin_path*/)
{
    // The factory has to exist before its resource directory can be set on it, which is what the call after
    // this one does.
    InitModule();
    use_resources_beside();
#if defined(__linux__)
    install_run_loop();
#endif
    return true;
}

void CLAP_ABI entry_deinit() { DeinitModule(); }

const void* CLAP_ABI entry_get_factory(const char* factory_id)
{
    if (factory_id != nullptr && std::strcmp(factory_id, CLAP_PLUGIN_FACTORY_ID) == 0)
        return &kFactory;
    return nullptr;
}

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION,
                                                              &entry_init,
                                                              &entry_deinit,
                                                              &entry_get_factory};

} // namespace clapwrap
} // namespace hldsp
