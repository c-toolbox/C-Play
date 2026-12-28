/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/gpuplayerslots.h"

#include <utils/backgroundtasks.h>

#include <sgct/log.h>
#include <sgct/opengl.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <format>
#include <string>
#endif

using namespace std::chrono_literals;

namespace {

bool rendersOnNvidia() {
    const auto *vendor = reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    return vendor && std::string_view(vendor).find("NVIDIA") != std::string_view::npos;
}

#ifndef _WIN32
// Only the players of this process are counted here.
std::atomic_int playersInProcess = 0;
#endif

// Whether the driver has room for one more context. Only the driver can tell, by creating one, and
// instead of returning an error it crashes when there is none. The crash is caught here, and the
// driver works on after it (tested with 610.88).
#if defined(_WIN32) && defined(_MSC_VER)
class DriverRoom {
public:
    using Answer = GpuPlayerSlot::Answer;

    Answer ask() {
        std::call_once(m_loaded, [this] { load(); });
        if (!m_create)
            return Answer::Yes;
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (Clock::now() < m_fullUntil)
            return Answer::No;
        if (m_state == State::Ready) {
            m_state = State::Creating;
            m_wanted = false;
            return Answer::Yes;
        }
        startTest();
        return Answer::Wait;
    }

    bool prepared() {
        std::call_once(m_loaded, [this] { load(); });
        if (!m_create)
            return true;
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_state == State::Ready || Clock::now() < m_fullUntil)
            return true;
        startTest();
        return false;
    }

    void created() {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_state == State::Creating)
            m_state = State::Idle;
        m_changed.notify_all();
    }

    int shortages() const { return m_shortages; }

private:
    using Clock = std::chrono::steady_clock;
    using Context = void *;
    using CreateFn = int(__stdcall *)(Context *, unsigned int, int);
    using DestroyFn = int(__stdcall *)(Context);
    enum class State { Idle, Ready, Creating };

    // One C-Play process at a time, from the test until its player is created. Locked while the
    // named object exists, like the slots.
    struct Gate {
        HANDLE handle = nullptr;
        Gate() {
            const auto end = Clock::now() + 3s;
            do {
                handle = CreateMutexW(nullptr, FALSE, L"Global\\C-Play-gpu-player-test");
                if (!handle || GetLastError() != ERROR_ALREADY_EXISTS)
                    return;
                CloseHandle(handle);
                handle = nullptr;
                std::this_thread::sleep_for(3ms);
            } while (Clock::now() < end);
        }
        ~Gate() {
            if (handle)
                CloseHandle(handle);
        }
        Gate(const Gate &) = delete;
        Gate &operator=(const Gate &) = delete;
    };

    void startTest() { // m_mutex held
        m_wanted = true;
        m_changed.notify_all();
        if (!m_running) {
            m_running = true;
            runInBackground("test for room for a video player", [this] { run(); });
        }
    }

    // On a thread that draws on the card, to find the card.
    void load() {
        const HMODULE cuda = LoadLibraryW(L"nvcuda.dll");
        if (!cuda)
            return;
        const auto find = [cuda](auto &function, const char *name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(GetProcAddress(cuda, name));
            return function != nullptr;
        };
        int(__stdcall *init)(unsigned int) = nullptr;
        int(__stdcall *devices)(unsigned int *, int *, unsigned int, int) = nullptr;
        CreateFn create = nullptr;
        if (!find(init, "cuInit") || !find(devices, "cuGLGetDevices_v2") || !find(create, "cuCtxCreate_v2")
            || !find(m_destroy, "cuCtxDestroy_v2") || init(0) != 0)
            return;
        unsigned int count = 0;
        constexpr int AllDevices = 1; // CU_GL_DEVICE_LIST_ALL
        if (devices(&count, &m_device, 1, AllDevices) != 0 || count == 0)
            return;
        m_create = create;
    }

    // No objects with destructors here: __try does not allow them.
    static int createGuarded(CreateFn create, Context *context, int device) {
        constexpr unsigned int BlockingSync = 4; // CU_CTX_SCHED_BLOCKING_SYNC, as mpv uses
        __try {
            return create(context, BlockingSync, device);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return -1;
        }
    }

    void run() {
        // Room for the player and for one more: another program can take one at any time.
        std::vector<Context> contexts;
        const auto destroyLast = [&] {
            m_destroy(contexts.back());
            contexts.pop_back();
        };
        std::unique_lock<std::mutex> lock(m_mutex);
        // For a moment more, as several videos are often loaded together.
        while (m_changed.wait_for(lock, 500ms, [this] { return m_wanted; })) {
            m_wanted = false;
            lock.unlock();
            const Gate gate;
            bool room = true;
            while (room && contexts.size() < 2) {
                Context context = nullptr;
                room = createGuarded(m_create, &context, m_device) == 0;
                if (room)
                    contexts.push_back(context);
            }
            if (room) {
                destroyLast();
            } else {
                while (!contexts.empty())
                    destroyLast();
            }
            lock.lock();
            if (!room) {
                ++m_shortages;
                m_fullUntil = Clock::now() + 1s;
                continue;
            }
            m_state = State::Ready;
            // Whoever asked may be gone by now.
            m_changed.wait_for(lock, 500ms, [this] { return m_state != State::Ready; });
            m_changed.wait_for(lock, 5s, [this] { return m_state != State::Creating; });
            m_state = State::Idle;
        }
        lock.unlock();
        while (!contexts.empty())
            destroyLast();
        lock.lock();
        m_running = false;
    }

    std::once_flag m_loaded;
    CreateFn m_create = nullptr;
    DestroyFn m_destroy = nullptr;
    int m_device = 0;

    std::mutex m_mutex;
    std::condition_variable m_changed;
    State m_state = State::Idle;
    bool m_wanted = false;
    bool m_running = false;
    Clock::time_point m_fullUntil{};
    std::atomic_int m_shortages = 0;
};
#else
class DriverRoom {
public:
    GpuPlayerSlot::Answer ask() { return GpuPlayerSlot::Answer::Yes; }
    bool prepared() { return true; }
    void created() {}
    int shortages() const { return 0; }
};
#endif

// Never destroyed: the test can still run when the program ends.
DriverRoom &driverRoom() {
    static auto *room = new DriverRoom();
    return *room;
}

} // namespace

GpuPlayerSlot::Answer GpuPlayerSlot::ask(bool mainVideo) {
    if (m_held && !m_waiting)
        return Answer::Yes;
    if (!rendersOnNvidia())
        return Answer::Yes;
    if (!m_held && !takeSlot(mainVideo))
        return Answer::No;
    const Answer answer = driverRoom().ask();
    m_waiting = answer == Answer::Wait;
    m_creating = answer == Answer::Yes;
    if (answer == Answer::No)
        release();
    return answer;
}

bool GpuPlayerSlot::acquire(bool mainVideo) {
    const auto end = std::chrono::steady_clock::now() + 5s;
    Answer answer = ask(mainVideo);
    while (answer == Answer::Wait && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(2ms);
        answer = ask(mainVideo);
    }
    if (answer == Answer::Wait)
        release();
    return answer == Answer::Yes;
}

void GpuPlayerSlot::created() {
    if (std::exchange(m_creating, false))
        driverRoom().created();
}

bool GpuPlayerSlot::prepared() {
    return !rendersOnNvidia() || driverRoom().prepared();
}

int GpuPlayerSlot::shortages() {
    return driverRoom().shortages();
}

bool GpuPlayerSlot::takeSlot(bool mainVideo) {
    const int limit = mainVideo ? Total : ForLayers;
#ifdef _WIN32
    // A slot is taken while its named object exists. Windows removes the object with the last
    // handle, so the slots of a process that crashed or was ended are free at once.
    // The main video starts from the end, to keep the slots of the layers for them.
    for (int i = 0; i < limit; ++i) {
        const std::wstring name = std::format(L"Global\\C-Play-gpu-player-{}", mainVideo ? limit - 1 - i : i);
        const HANDLE handle = CreateMutexW(nullptr, FALSE, name.c_str());
        if (handle && GetLastError() != ERROR_ALREADY_EXISTS) {
            m_handle = handle;
            m_held = true;
            return true;
        }
        if (handle)
            CloseHandle(handle);
    }
    return false;
#else
    if (playersInProcess.fetch_add(1) >= limit) {
        --playersInProcess;
        return false;
    }
    m_held = true;
    return true;
#endif
}

void GpuPlayerSlot::release() {
    created();
    m_waiting = false;
    if (!m_held)
        return;
    m_held = false;
#ifdef _WIN32
    CloseHandle(static_cast<HANDLE>(m_handle));
    m_handle = nullptr;
#else
    --playersInProcess;
#endif
}
