/*
    ixi audio — plugin state from host threads (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later

    Hosts call getStateInformation / setStateInformation and the processor's destructor from their
    own thread (the LV2 wrapper on Linux always does), while the message thread runs the editor and
    timers on the same data. Applying a session there races the editor: ThreadSanitizer found 21
    races in Slicer (e.g. a colour vector erased while being painted) -> heap corruption.

    A plain juce::MessageManagerLock is not enough: JUCE-based hosts block their message thread
    while they ask for the state from another thread, and waiting forever for it deadlocks both
    (seen with JUCE's own VST3 host). So: lock with a time limit, and if it fails
      - getState returns the state cached on the message thread (refreshed every second and after
        every setState), or a setState still waiting to be applied;
      - setState keeps the data and applies it on the message thread just after (AsyncUpdater).

    Pattern in the processor (class derives from juce::AsyncUpdater and has a juce::Timer):

        std::unique_ptr<ixi::TimedMessageLock> destructionLock;   // FIRST member: released last
        juce::CriticalSection stateCacheLock;
        juce::MemoryBlock stateCache, pendingState;               // under stateCacheLock
        bool hasPendingState = false;

        ~Processor() override { destructionLock = ixi::TimedMessageLock::ifNeeded(); cancelPendingUpdate(); ... }

        void getStateInformation (juce::MemoryBlock& dest) override
        {
            const auto mm = ixi::TimedMessageLock::ifNeeded();
            if (mm == nullptr || mm->isLocked())
            {
                {   // a setState still waiting for the message thread is the newest state
                    const juce::ScopedLock sl (stateCacheLock);
                    if (hasPendingState) { dest = pendingState; return; }
                }
                writeState (dest);
                return;
            }
            const juce::ScopedLock sl (stateCacheLock);
            dest = hasPendingState ? pendingState : stateCache;
        }
        void setStateInformation (const void* data, int size) override
        {
            const auto mm = ixi::TimedMessageLock::ifNeeded();
            if (mm == nullptr || mm->isLocked())
            {
                { const juce::ScopedLock sl (stateCacheLock); hasPendingState = false; pendingState.reset(); }
                readState (data, size);
                refreshStateCache();
                return;
            }
            { const juce::ScopedLock sl (stateCacheLock); pendingState.replaceAll (data, (size_t) size); hasPendingState = true; }
            triggerAsyncUpdate();
        }
        void handleAsyncUpdate() override        // message thread
        {
            juce::MemoryBlock mb;
            { const juce::ScopedLock sl (stateCacheLock); if (! hasPendingState) return;
              mb = std::move (pendingState); pendingState.reset(); hasPendingState = false; }
            readState (mb.getData(), (int) mb.getSize());
            refreshStateCache();
        }
        void refreshStateCache()                 // message thread: end of the constructor, timer, after readState
        {
            juce::MemoryBlock mb; writeState (mb);
            const juce::ScopedLock sl (stateCacheLock); stateCache = std::move (mb);
        }

    writeState / readState are the app's real get/set (message thread, or with the lock held).
    Test: a thread calling set/getState 300 times while the editor runs on the message thread,
    built with -fsanitize=thread: no reports (see scripts/tsan-build.sh).
*/
#pragma once

#include <juce_events/juce_events.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace ixi
{
/** Locks the message thread from another thread, giving up after timeoutMs. */
class TimedMessageLock
{
public:
    explicit TimedMessageLock (int timeoutMs)
    {
        std::mutex m;
        std::condition_variable cv;
        bool finished = false;
        std::thread watchdog ([&]
        {
            std::unique_lock<std::mutex> l (m);
            if (! cv.wait_for (l, std::chrono::milliseconds (timeoutMs), [&] { return finished; }))
                lock.abort();   // makes tryEnter() return false
        });
        locked = lock.tryEnter();
        {
            const std::lock_guard<std::mutex> l (m);
            finished = true;
        }
        cv.notify_one();
        watchdog.join();
    }

    ~TimedMessageLock()
    {
        if (locked) lock.exit();
    }

    bool isLocked() const noexcept { return locked; }

    /** nullptr when there is nothing to lock (no message manager, or this already is the message
        thread / already holds the lock): go ahead directly. Otherwise check isLocked(). */
    static std::unique_ptr<TimedMessageLock> ifNeeded (int timeoutMs = 200)
    {
        auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        if (mm == nullptr || mm->isThisTheMessageThread() || mm->currentThreadHasLockedMessageManager())
            return {};
        return std::make_unique<TimedMessageLock> (timeoutMs);
    }

private:
    juce::MessageManager::Lock lock;
    bool locked = false;
    JUCE_DECLARE_NON_COPYABLE (TimedMessageLock)
};
} // namespace ixi
