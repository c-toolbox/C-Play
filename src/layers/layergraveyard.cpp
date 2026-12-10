/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "layergraveyard.h"

#include <layers/baselayer.h>

#include <QCoreApplication>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// How long a view may keep a removed layer before it is stopped anyway, so its audio ends.
constexpr auto kStopGrace = std::chrono::milliseconds(300);
constexpr int kStopPollMs = 20;

struct Entry {
    std::shared_ptr<BaseLayer> layer;
    Clock::time_point buriedAt;
    bool stopping = false; // stop() is running on the GUI thread
    bool stopped = false;
};

struct State {
    std::mutex mutex;
    std::vector<Entry> entries;
    bool stopPassQueued = false;
    std::atomic_int collectors{0};
};

// Never destroyed: layers left at exit must not be destroyed after Qt and mpv are gone.
State &state() {
    static State *s = new State();
    return *s;
}

void stopPass();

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
    if (!layer)
        return true;
    State &s = state();
    if (s.collectors.load() == 0 || !qApp)
        return false;

    std::lock_guard<std::mutex> lock(s.mutex);
    const bool known = std::any_of(s.entries.cbegin(), s.entries.cend(),
                                   [&layer](const Entry &e) { return e.layer == layer; });
    if (!known) {
        s.entries.push_back({layer, Clock::now()});
        queueStopPassLocked(s, 0);
    }
    return true;
}

void attachCollector() {
    ++state().collectors;
}

void collect() {
    State &s = state();
    std::vector<std::shared_ptr<BaseLayer>> dead;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.entries.empty())
            return;
        auto it = s.entries.begin();
        while (it != s.entries.end()) {
            if (it->stopped && it->layer.use_count() == 1) {
                dead.push_back(std::move(it->layer));
                it = s.entries.erase(it);
            } else {
                ++it;
            }
        }
    }
    // Destroyed here, outside the lock: a destructor may join threads or take other locks.
    dead.clear();
}

void detachCollector() {
    State &s = state();
    if (--s.collectors > 0)
        return;
    std::vector<Entry> left;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        left.swap(s.entries);
    }
    // Shutdown: whatever only the graveyard held is destroyed here, with the context current.
    left.clear();
}

} // namespace LayerGraveyard
