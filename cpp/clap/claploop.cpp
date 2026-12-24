#include "claploop.h"

#if defined(__linux__)

#include <poll.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <utility>

using namespace Steinberg;

namespace hldsp
{
namespace clapwrap
{

namespace
{

// Milliseconds on the clock that ignores the wall and the timezone: an alarm armed before a suspend must not
// fire once per millisecond after it, which is what a wall-clock stamp would do to every due time at once.
int64_t stamp_ms()
{
    timespec at = {};
    clock_gettime(CLOCK_MONOTONIC, &at);
    return static_cast<int64_t>(at.tv_sec) * 1000 + at.tv_nsec / 1000000;
}

// What a descriptor becoming readable means to the handlers here. XCB is handed the same fd it reads its
// events from, and a connection that died is reported the same way so the toolkit gets the chance to notice
// it and drop the handler itself.
constexpr short kReadyBits = POLLIN | POLLERR | POLLHUP | POLLNVAL;

// How far ahead a poll() is allowed to sleep for the next alarm. An interval this long is not what the loop
// was built for, and the cap is also what keeps the subtraction above inside the int poll() takes.
constexpr int64_t kSleepCap = 1000;

} // namespace

RunLoop& RunLoop::instance()
{
    // Built on the first frame that asks for a run loop and stopped, with its thread, when the module is
    // unloaded: the object is never deleted through a base pointer, because the counts are stubs.
    static RunLoop loop;
    return loop;
}

RunLoop::RunLoop()
{
    int ends[2] = {-1, -1};
    if (pipe(ends) == 0)
    {
        wake_read_ = ends[0];
        wake_write_ = ends[1];
    }
}

RunLoop::~RunLoop()
{
    {
        std::lock_guard<std::mutex> held(lock_);
        quit_ = true;
    }
    if (wake_write_ >= 0)
    {
        const char byte = 'q';
        const ssize_t written = write(wake_write_, &byte, 1);
        (void)written; // a loop on its way out has nowhere to report a failed wake-up
    }
    if (thread_.joinable())
        thread_.join();
    if (wake_read_ >= 0)
        close(wake_read_);
    if (wake_write_ >= 0)
        close(wake_write_);
}

tresult PLUGIN_API RunLoop::queryInterface(const TUID iid, void** obj)
{
    if (obj == nullptr)
        return kInvalidArgument;
    *obj = nullptr;
    // The frame's own query for this interface, and the base one: nothing else is asked of a run loop, and
    // the SDK's editor comes looking for exactly this iid (vst3editor.cpp:1199).
    if (iid != nullptr && (std::memcmp(iid, FUnknown::iid, sizeof(TUID)) == 0 ||
                           std::memcmp(iid, Linux::IRunLoop::iid, sizeof(TUID)) == 0))
    {
        *obj = static_cast<Linux::IRunLoop*>(this);
        return kResultOk;
    }
    return kNoInterface;
}

void RunLoop::nudge()
{
    if (wake_write_ >= 0)
    {
        const char byte = 'w';
        const ssize_t written = write(wake_write_, &byte, 1);
        (void)written; // one byte per change, and the worker empties the pipe whenever it wakes
    }
}

void RunLoop::watch(const clap_host_t* host)
{
    std::lock_guard<std::mutex> held(lock_);
    for (const clap_host_t* one : hosts_)
    {
        if (one == host)
            return;
    }
    hosts_.push_back(host);
}

void RunLoop::unwatch(const clap_host_t* host)
{
    std::lock_guard<std::mutex> held(lock_);
    for (size_t at = 0; at < hosts_.size(); at++)
    {
        if (hosts_[at] != host)
            continue;
        hosts_.erase(hosts_.begin() + static_cast<long>(at));
        return;
    }
}

tresult PLUGIN_API RunLoop::registerEventHandler(Linux::IEventHandler* handler, Linux::FileDescriptor fd)
{
    if (handler == nullptr || fd < 0)
        return kInvalidArgument;
    std::lock_guard<std::mutex> held(lock_);
    // A descriptor is watched once: the same rule the SDK's own host-side loop applies (irunloopimpl.h:79),
    // and VSTGUI never asks twice for one connection. A duplicate here would call its handler once per ready
    // bit it read, which for XCB means the same events delivered twice.
    for (const Watch& one : watches_)
    {
        if (one.fd == fd || one.handler == handler)
            return kInvalidArgument;
    }
    watches_.push_back(Watch{handler, fd, false});
    if (!thread_.joinable())
        thread_ = std::thread(&RunLoop::worker, this);
    nudge();
    return kResultTrue;
}

tresult PLUGIN_API RunLoop::unregisterEventHandler(Linux::IEventHandler* handler)
{
    if (handler == nullptr)
        return kInvalidArgument;
    std::lock_guard<std::mutex> held(lock_);
    for (size_t at = 0; at < watches_.size(); at++)
    {
        if (watches_[at].handler != handler)
            continue;
        watches_.erase(watches_.begin() + static_cast<long>(at));
        nudge();
        return kResultTrue;
    }
    return kResultFalse; // never registered, or already dropped
}

tresult PLUGIN_API RunLoop::registerTimer(Linux::ITimerHandler* handler, Linux::TimerInterval milliseconds)
{
    if (handler == nullptr || milliseconds == 0)
        return kInvalidArgument;
    std::lock_guard<std::mutex> held(lock_);
    // VSTGUI's own Timer stops before it starts again (x11timer.cpp), so a handler already here means
    // something else re-armed it; two entries would fire it twice per period.
    for (const Alarm& one : alarms_)
    {
        if (one.handler == handler)
            return kInvalidArgument;
    }
    const int64_t every = static_cast<int64_t>(milliseconds);
    alarms_.push_back(Alarm{handler, every, stamp_ms() + every, false});
    if (!thread_.joinable())
        thread_ = std::thread(&RunLoop::worker, this);
    nudge();
    return kResultTrue;
}

tresult PLUGIN_API RunLoop::unregisterTimer(Linux::ITimerHandler* handler)
{
    if (handler == nullptr)
        return kInvalidArgument;
    std::lock_guard<std::mutex> held(lock_);
    for (size_t at = 0; at < alarms_.size(); at++)
    {
        if (alarms_[at].handler != handler)
            continue;
        alarms_.erase(alarms_.begin() + static_cast<long>(at));
        nudge();
        return kResultTrue;
    }
    return kResultFalse;
}

void RunLoop::pump()
{
    // Collected under the lock and called back outside it: a handler sizes its window, and sizing a window
    // reaches IPlugFrame::resizeView and the host, which may ask for another registration on this same loop.
    std::vector<std::pair<Linux::IEventHandler*, int>> events;
    std::vector<Linux::ITimerHandler*> firings;
    {
        std::lock_guard<std::mutex> held(lock_);
        asked_ = false; // whatever the worker marks from here on gets its own request
        for (Watch& one : watches_)
        {
            if (!one.ready)
                continue;
            one.ready = false;
            events.push_back(std::make_pair(one.handler, one.fd));
        }
        for (Alarm& one : alarms_)
        {
            if (!one.ready)
                continue;
            one.ready = false;
            firings.push_back(one.handler);
        }
    }
    // Events ahead of timers, so a redraw timer sees the pointer motion of the same round rather than the
    // motion it has not read yet.
    for (const auto& one : events)
        one.first->onFDIsSet(one.second);
    for (Linux::ITimerHandler* one : firings)
        one->onTimer();
}

void RunLoop::worker()
{
    std::vector<pollfd> slots;
    std::vector<Watch> taken;
    const clap_host_t* wake = nullptr;

    for (;;)
    {
        int timeout = -1;
        {
            std::lock_guard<std::mutex> held(lock_);
            if (quit_)
                return;
            taken = watches_;
            slots.clear();
            // The wake-up pipe first, always at index 0. A negative descriptor is the one case poll() is
            // documented to ignore with revents left at zero, which is how a failed pipe() is survived
            // without a second copy of this loop.
            slots.push_back(pollfd{wake_read_, POLLIN, 0});
            for (const Watch& one : taken)
                slots.push_back(pollfd{one.fd, POLLIN, 0});
            const int64_t now = stamp_ms();
            for (const Alarm& one : alarms_)
            {
                int64_t left = one.due - now;
                if (left < 0)
                    left = 0;
                if (left > kSleepCap)
                    left = kSleepCap;
                if (timeout < 0 || static_cast<int>(left) < timeout)
                    timeout = static_cast<int>(left);
            }
        }

        // No lock is held here: registering a descriptor from the main thread has to be able to finish while
        // this sleeps. Without timers the wait is unbounded, and it is the pipe write that ends it.
        const int woke = poll(slots.data(), static_cast<nfds_t>(slots.size()), timeout);
        if (woke < 0)
        {
            if (errno == EINTR)
                continue;
            return;
        }
        if (slots[0].revents & POLLIN)
        {
            char drained[64];
            while (read(wake_read_, drained, sizeof(drained)) > 0)
            {
            }
        }

        bool any = false;
        wake = nullptr;
        {
            std::lock_guard<std::mutex> held(lock_);
            if (quit_)
                return;
            // Matched by descriptor, not by slot: the tables may have been rewritten while this slept, and a
            // handler withdrawn in that window is one that must not be called.
            for (size_t at = 1; at < slots.size(); at++)
            {
                if (!(slots[at].revents & kReadyBits))
                    continue;
                for (Watch& one : watches_)
                {
                    if (one.fd == slots[at].fd)
                    {
                        one.ready = true;
                        any = true;
                    }
                }
            }
            const int64_t now = stamp_ms();
            for (Alarm& one : alarms_)
            {
                if (one.due > now)
                    continue;
                one.ready = true;
                // Armed from this round rather than from the missed one, so a host that was busy for a second
                // gets one timer call afterwards instead of a hundred.
                one.due = now + one.every;
                any = true;
            }
            // One request at a time: pump() clears the flag when it takes what is marked, and anything marked
            // after that has this same drain to reach it or asks again.
            if (any && !asked_ && !hosts_.empty())
            {
                asked_ = true;
                wake = hosts_.front();
            }
        }
        if (wake != nullptr)
            // Outside the lock, because the host is free to run on_main_thread - and pump(), which takes it -
            // as soon as it is asked.
            wake->request_callback(wake);
    }
}

} // namespace clapwrap
} // namespace hldsp

#endif // __linux__
