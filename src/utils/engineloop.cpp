/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/engineloop.h"

#include <sgct/engine.h>
#include <sgct/log.h>
#include <GLFW/glfw3.h>

#include <chrono>
#include <exception>
#include <format>
#include <mutex>
#include <string>

bool runEngineLoop() {
    using Clock = std::chrono::steady_clock;
    constexpr int MaxErrors = 20;
    constexpr auto Period = std::chrono::seconds(10);

    Clock::time_point periodStart = Clock::now();
    int errors = 0;
    while (true) {
        std::string error;
        try {
            sgct::Engine::instance().exec();
            return true;
        } catch (const std::exception &e) {
            error = e.what();
        } catch (...) {
            error = "unknown error";
        }

        if (Clock::now() - periodStart > Period) {
            periodStart = Clock::now();
            errors = 0;
        }
        if (++errors >= MaxErrors) {
            sgct::Log::Error(std::format("Error while rendering: {}. Giving up after {} errors", error, errors));
            return false;
        }
        sgct::Log::Error(std::format("Error while rendering, continuing with the next frame: {}", error));
    }
}

void logGlfwErrors() {
    glfwSetErrorCallback([](int code, const char *description) {
        // The same error can come back every frame.
        static std::mutex mutex;
        static int lastCode = 0;
        static std::chrono::steady_clock::time_point lastTime{};
        const std::lock_guard<std::mutex> lock(mutex);
        const auto now = std::chrono::steady_clock::now();
        if (code == lastCode && now - lastTime < std::chrono::seconds(10))
            return;
        lastCode = code;
        lastTime = now;
        sgct::Log::Error(std::format("GLFW error ({}): {}", code, description ? description : ""));
    });
}
