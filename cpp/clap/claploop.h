#pragma once

// A CLAP host hands the editor a window to embed in, and nothing else: the gui extension has no counterpart
// to the run loop VSTGUI's Linux back end insists on. vst3editor.cpp:1354 wraps the IPlugFrame in the config's
// runLoop member whether or not that frame answers Steinberg::Linux::IRunLoop, so x11frame.cpp:644 lets the
// toolkit's own RunLoop::init() through in both cases - and that init registers the XCB descriptor on the
// platform factory's loop, which a CLAP load has never filled (see install_run_loop in entry.cpp). On Windows
// the pump belongs to the host's message loop instead, so the same editor code asks for nothing. Here the
// CLAP build answers the query itself, with this loop.
//
// The loop owns one thread, and that thread never touches the editor. It watches the descriptors VSTGUI
// registers - in practice the one XCB connection the toolkit keeps for the whole process
// (x11platform.cpp:379) - plus the timers registered on top, and when either is ready it only records that
// and asks the host to come back (clap_host_t::request_callback). The handlers themselves run in pump(),
// called from Product::on_main_thread, which is the host's main thread: the same single thread every gui
// entry point, every IPlugView method and every parameter edit of this plug-in already arrives on. Nothing
// reaches the view from the watching thread, so there is no second thread to keep away from the editor and
// nothing to hold a lock around it for; the mutex below guards the two tables that thread reads.

#include "clap/clap.h" // clap_host_t, named by both branches below

#if defined(__linux__)

#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/gui/iplugview.h"

namespace hldsp
{
namespace clapwrap
{

class RunLoop final : public Steinberg::Linux::IRunLoop
{
public:
    // One loop for the module rather than one per plug-in instance, because that is what VSTGUI keeps: the
    // connection and the window handlers behind a frame are a process-wide singleton of their own
    // (x11platform.cpp:379), and the platform factory holds a single loop for every frame in the process -
    // here, this object behind the SDK's adapter, installed once in entry.cpp. A per-instance loop would be
    // left installed by a frame whose instance is gone.
    static RunLoop& instance();

    // Hosts with an editor open. request_callback wakes a main thread rather than a plug-in, and CLAP has one
    // main thread for the process, so the first of them runs pump() for every editor in it.
    void watch(const clap_host_t* host);
    void unwatch(const clap_host_t* host);

    // Everything that became ready since the last call, on the host's main thread.
    void pump();

    Steinberg::tresult PLUGIN_API registerEventHandler(Steinberg::Linux::IEventHandler* handler,
                                                        Steinberg::Linux::FileDescriptor fd) override;
    Steinberg::tresult PLUGIN_API unregisterEventHandler(Steinberg::Linux::IEventHandler* handler) override;
    Steinberg::tresult PLUGIN_API registerTimer(Steinberg::Linux::ITimerHandler* handler,
                                                Steinberg::Linux::TimerInterval milliseconds) override;
    Steinberg::tresult PLUGIN_API unregisterTimer(Steinberg::Linux::ITimerHandler* handler) override;

    // The only reference to this object is the module's, so the counts are the same stubs the other shims
    // use: a real count would let an IPtr<> member delete a loop the other frames still point at.
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1u; }
    Steinberg::uint32 PLUGIN_API release() override { return 1u; }

private:
    RunLoop();
    ~RunLoop();
    RunLoop(const RunLoop&) = delete;
    RunLoop& operator=(const RunLoop&) = delete;

    struct Watch
    {
        Steinberg::Linux::IEventHandler* handler;
        int fd;
        bool ready; // set by the watching thread, read and cleared by pump()
    };
    struct Alarm
    {
        Steinberg::Linux::ITimerHandler* handler;
        int64_t every; // milliseconds between firings, the interval it was registered with
        int64_t due;   // on the same monotonic clock worker() measures against
        bool ready;
    };

    void worker();
    // With the tables locked: one byte into the pipe, which is how a thread asleep in poll() is made to look
    // at the descriptor set again.
    void nudge();

    std::mutex lock_; // the two tables, the host list, the asked flag, the quit flag
    std::vector<Watch> watches_;
    std::vector<Alarm> alarms_;
    std::vector<const clap_host_t*> hosts_;
    bool asked_ = false; // a request_callback is already waiting to be serviced
    int wake_read_ = -1;
    int wake_write_ = -1;
    std::thread thread_;
    bool quit_ = false;
};

inline void run_loop_watch(const clap_host_t* host)
{
    RunLoop::instance().watch(host);
}
inline void run_loop_unwatch(const clap_host_t* host)
{
    RunLoop::instance().unwatch(host);
}
inline void run_loop_pump()
{
    RunLoop::instance().pump();
}

} // namespace clapwrap
} // namespace hldsp

#else // the host's message loop is the pump here and the editor has exactly one thread, so there is nothing
      // to watch, wake or drain.

namespace hldsp
{
namespace clapwrap
{

inline void run_loop_watch(const clap_host_t*) {}
inline void run_loop_unwatch(const clap_host_t*) {}
inline void run_loop_pump() {}

} // namespace clapwrap
} // namespace hldsp

#endif // __linux__
