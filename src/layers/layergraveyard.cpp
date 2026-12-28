/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "layergraveyard.h"

#include <layers/baselayer.h>
#include <utils/backgroundtasks.h>

#include <QCoreApplication>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// How long a view may keep a removed layer before it is stopped anyway, so its audio ends.
constexpr auto kStopGrace = std::chrono::milliseconds(300);
constexpr int kStopPollMs = 20;
// When the program ends, for layers that are being closed. A web request can take 8 seconds.
constexpr auto kShutdownWait = std::chrono::seconds(10);

struct Entry {
    std::shared_ptr<BaseLayer> layer;
    Clock::time_point buriedAt;
    bool stopping = false; // stop() is running on the GUI thread
    bool stopped = false;
    bool holdsPlayer = false;
};

// Stopped and held by nobody else.
struct Closing {
    std::shared_ptr<BaseLayer> layer;
    bool holdsPlayer = false;
    std::shared_ptr<std::atomic_bool> slowPartsDone; // set once they are being closed
};

struct State {
    std::mutex mutex;
    std::vector<Entry> entries;
    std::map<BaseLayer::LayerType, int> types; // of all layers that are not destroyed yet
    std::atomic_int players{0};                // that are still to be given back
    std::mutex closingMutex;                   // for the collectors. Taken before the other one.
    std::vector<Closing> closing;
    bool stopPassQueued = false;
    std::atomic_int collectors{0};
};

// Never destroyed: layers left at exit must not be destroyed after Qt and mpv are gone.
State &state() {
    static State *s = new State();
    return *s;
}

void stopPass();
void queueStopPassLocked(State &s, int delayMs);

bool take(const std::shared_ptr<BaseLayer> &layer, bool stopped) {
    if (!layer)
        return true;
    State &s = state();
    if (s.collectors.load() == 0 || !qApp)
        return false;

    std::lock_guard<std::mutex> lock(s.mutex);
    const bool known = std::any_of(s.entries.cbegin(), s.entries.cend(),
                                   [&layer](const Entry &e) { return e.layer == layer; });
    if (known)
        return true;
    const bool holdsPlayer = layer->holdsPlayer();
    s.entries.push_back({.layer = layer, .buriedAt = Clock::now(), .stopped = stopped, .holdsPlayer = holdsPlayer});
    ++s.types[layer->type()];
    if (holdsPlayer)
        ++s.players;
    if (!stopped)
        queueStopPassLocked(s, 0);
    return true;
}

// On the thread with the OpenGL context, without a lock: a destructor may join threads, bury
// other layers or take other locks.
void destroy(std::shared_ptr<BaseLayer> layer) {
    const BaseLayer::LayerType type = layer->type();
    layer.reset();
    State &s = state();
    const std::lock_guard<std::mutex> lock(s.mutex);
    --s.types[type];
}

// Returns true when the layer can be destroyed.
bool closeStep(Closing &c) {
    if (c.slowPartsDone)
        return *c.slowPartsDone;
    if (!c.layer->readyToClose())
        return false;
    if (std::exchange(c.holdsPlayer, false))
        --state().players;
    if (!c.layer->closesSlowly())
        return true;
    c.slowPartsDone = std::make_shared<std::atomic_bool>(false);
    // The graveyard holds the layer until this is done. The task must not hold it, or it could
    // be the one to destroy it, without an OpenGL context.
    runInBackground("layer closing", [layer = c.layer.get(), done = c.slowPartsDone] {
        struct Finally {
            std::atomic_bool &flag;
            ~Finally() { flag = true; }
        } const finally{*done};
        layer->closeSlowParts();
    });
    return false;
}

// Caller holds the mutex.
void queueStopPassLocked(State &s, int delayMs) {
    if (s.stopPassQueued || !qApp)
        return;
    s.stopPassQueued = true;
    if (delayMs <= 0)
        QMetaObject::invokeMethod(qApp, &stopPass, Qt::QueuedConnection);
    else
        QTimer::singleShot(delayMs, qApp, &stopPass); // only called on the GUI thread
}

// GUI thread.
void stopPass() {
    State &s = state();
    std::vector<std::shared_ptr<BaseLayer>> toStop;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.stopPassQueued = false;
        const Clock::time_point now = Clock::now();
        for (Entry &e : s.entries) {
            if (e.stopped || e.stopping)
                continue;
            if (e.layer.use_count() == 1 || now - e.buriedAt >= kStopGrace) {
                e.stopping = true;
                toStop.push_back(e.layer);
            }
        }
    }

    for (const auto &layer : toStop)
        layer->stop();

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        bool waiting = false;
        for (Entry &e : s.entries) {
            if (e.stopping) {
                e.stopping = false;
                e.stopped = true;
            } else if (!e.stopped) {
                waiting = true;
            }
        }
        if (waiting)
            queueStopPassLocked(s, kStopPollMs);
    }
    // The entries still hold these layers: dropping the copies here never destroys one.
}

} // namespace

namespace LayerGraveyard {

bool bury(const std::shared_ptr<BaseLayer> &layer) {
    return take(layer, false);
}

bool buryStopped(const std::shared_ptr<BaseLayer> &layer) {
    return take(layer, true);
}

bool closes(BaseLayer::LayerType type) {
    State &s = state();
    const std::lock_guard<std::mutex> lock(s.mutex);
    const auto it = s.types.find(type);
    return it != s.types.end() && it->second > 0;
}

bool closesPlayers() {
    return state().players > 0;
}

void attachCollector() {
    ++state().collectors;
}

void collect() {
    State &s = state();
    std::vector<std::shared_ptr<BaseLayer>> dead;
    {
        // Another view's thread is at it: nothing to wait for.
        const std::unique_lock<std::mutex> closingLock(s.closingMutex, std::try_to_lock);
        if (!closingLock)
            return;
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            std::erase_if(s.entries, [&s](Entry &e) {
                if (!e.stopped || e.layer.use_count() != 1)
                    return false;
                s.closing.push_back({.layer = std::move(e.layer), .holdsPlayer = e.holdsPlayer});
                return true;
            });
        }
        std::erase_if(s.closing, [&dead](Closing &c) {
            if (!closeStep(c))
                return false;
            dead.push_back(std::move(c.layer));
            return true;
        });
    }
    for (auto &layer : dead)
        destroy(std::move(layer));
}

void detachCollector() {
    State &s = state();
    if (--s.collectors > 0)
        return;
    std::vector<Entry> left;
    std::vector<Closing> closing;
    {
        const std::lock_guard<std::mutex> closingLock(s.closingMutex);
        std::lock_guard<std::mutex> lock(s.mutex);
        left.swap(s.entries);
        closing.swap(s.closing);
        s.types.clear();
        s.players = 0;
    }
    // Shutdown: whatever only the graveyard held is destroyed here, with the context current.
    left.clear();
    const Clock::time_point giveUp = Clock::now() + kShutdownWait;
    for (Closing &c : closing) {
        while (c.slowPartsDone && !*c.slowPartsDone && Clock::now() < giveUp)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (c.slowPartsDone && !*c.slowPartsDone)
            new std::shared_ptr<BaseLayer>(std::move(c.layer)); // still in use: never destroyed
        else
            c.layer.reset();
    }
}

} // namespace LayerGraveyard
