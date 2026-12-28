/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "backgroundtasks.h"

#include <utils/guardedthread.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>

namespace {
struct Running {
    std::mutex mutex;
    std::condition_variable ended;
    int count = 0;

    void add(int n) {
        {
            const std::lock_guard<std::mutex> lock(mutex);
            count += n;
        }
        ended.notify_all();
    }
};

// Never destroyed: a task that takes too long can end after everything else is gone.
Running &running() {
    static auto *r = new Running();
    return *r;
}
} // namespace

void runInBackground(const char *name, std::function<void()> task) {
    auto guarded = guardedThread(name, std::move(task));
    running().add(1);
    try {
        std::thread([guarded]() mutable {
            guarded();
            running().add(-1);
        }).detach();
    } catch (const std::system_error &) {
        // No thread to be had: then the caller has to wait after all.
        guarded();
        running().add(-1);
    }
}

void waitForBackgroundTasks() {
    Running &r = running();
    std::unique_lock<std::mutex> lock(r.mutex);
    r.ended.wait_for(lock, std::chrono::seconds(5), [&r] { return r.count == 0; });
}
