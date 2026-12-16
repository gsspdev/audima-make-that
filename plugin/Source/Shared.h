// Small thread-safe hand-offs between the audio thread and everything else.
// The audio thread only ever try-locks, so it never waits.
#pragma once

#include "Controllers.h"
#include "Engine.h"

#include <atomic>
#include <cstring>
#include <vector>

namespace drift
{
class TinyLock
{
public:
    void lock() { while (flag.test_and_set (std::memory_order_acquire)) {} }
    bool tryLock() { return ! flag.test_and_set (std::memory_order_acquire); }
    void unlock() { flag.clear (std::memory_order_release); }

private:
    std::atomic_flag flag = ATOMIC_FLAG_INIT;
};

/** Latest hand positions from each tracker; the audio thread merges them. */
class HandHub
{
public:
    enum Source { browser, camera, mouse, numSources };
    static constexpr double kFreshMs = 300.0;

    void push (Source s, const Point* pts, int n, double nowMs)
    {
        n = std::min (n, kMaxHands);
        lock.lock();
        auto& slot = slots[s];
        for (int i = 0; i < n; ++i)
            slot.pts[i] = pts[i];
        slot.n = n;
        slot.timeMs = nowMs;
        slot.seq++;
        lock.unlock();
        frames[s].fetch_add (1, std::memory_order_relaxed);
    }

    /** Audio thread. Returns true when there is a new merged frame to feed the engine:
        a tracker delivered one, or every tracker went quiet while hands were showing. */
    bool pull (Point* out, int& n, double nowMs)
    {
        if (! lock.tryLock())
            return false;
        Slot copy[numSources];
        std::memcpy (copy, slots, sizeof (slots));
        lock.unlock();

        const auto fresh = [&] (Source s) { return copy[s].seq != 0 && nowMs - copy[s].timeMs < kFreshMs; };
        n = 0;
        uint32_t version = 0;
        const int tracker = fresh (browser) ? browser : (fresh (camera) ? camera : -1);
        for (int s : { tracker, fresh (mouse) ? (int) mouse : -1 })
        {
            if (s < 0)
                continue;
            version = version * 31u + copy[s].seq + (uint32_t) (s + 1) * 1000003u;
            for (int i = 0; i < copy[s].n && n < kMaxHands; ++i)
                out[n++] = copy[s].pts[i];
        }
        const bool changed = version != lastVersion;
        lastVersion = version;
        activeTracker.store (tracker, std::memory_order_relaxed);
        return changed;
    }

    /** -1 = none, otherwise the Source currently driving the engine. */
    int tracker() const { return activeTracker.load (std::memory_order_relaxed); }
    uint32_t frameCount (Source s) const { return frames[s].load (std::memory_order_relaxed); }

private:
    struct Slot
    {
        Point pts[kMaxHands];
        int n = 0;
        double timeMs = 0;
        uint32_t seq = 0;
    };
    TinyLock lock;
    Slot slots[numSources];
    uint32_t lastVersion = 0;
    std::atomic<int> activeTracker { -1 };
    std::atomic<uint32_t> frames[numSources] = {};
};

/** Controller and UI actions on their way to the audio thread. */
class ActionQueue
{
public:
    void push (const Action& a)
    {
        lock.lock();
        if (count < kCapacity)
            items[count++] = a;
        lock.unlock();
    }

    int drain (Action* out, int maxItems)
    {
        if (! lock.tryLock())
            return 0;
        const int n = std::min (count, maxItems);
        std::memcpy (out, items, sizeof (Action) * (size_t) n);
        std::memmove (items, items + n, sizeof (Action) * (size_t) (count - n));
        count -= n;
        lock.unlock();
        return n;
    }

private:
    static constexpr int kCapacity = 256;
    TinyLock lock;
    Action items[kCapacity];
    int count = 0;
};

/** What the editor, the tracker page and the Push LEDs need to draw. */
struct Snapshot
{
    struct HandView
    {
        float x = 0, h = 0;
        int role = 0; // 0 none, 1 play, 2 sculpt
        bool inField = false;
    };
    HandView hands[kMaxHands];
    int numHands = 0;
    uint32_t activeRegions = 0, padsDown = 0, keysDown = 0;
    bool buttons[8] = {};
    int knobs[8] = {};
    int press = 0, pulse = 0, sway = 64, voices = 0;
    char lastEvent[96] = "ready";
};

class SnapshotBox
{
public:
    void write (const Snapshot& s) // audio thread
    {
        if (! lock.tryLock())
            return;
        value = s;
        lock.unlock();
    }
    Snapshot read()
    {
        lock.lock();
        const Snapshot s = value;
        lock.unlock();
        return s;
    }

private:
    TinyLock lock;
    Snapshot value;
};

/** The latest downscaled camera frame, written by the camera thread and read by the editor. */
struct CameraPreview
{
    TinyLock lock;
    int width = 0, height = 0;
    uint32_t frame = 0; // bumps on every change
    std::vector<uint32_t> argb; // opaque 0xAARRGGBB, row-major
};
} // namespace drift
