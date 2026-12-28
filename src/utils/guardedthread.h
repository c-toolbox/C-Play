/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GUARDEDTHREAD_H
#define GUARDEDTHREAD_H

#include <sgct/log.h>

#include <concepts>
#include <exception>
#include <format>
#include <functional>
#include <utility>

/**
 * Wraps the function of a thread. An exception that leaves a thread ends the whole program, and
 * with it the show; here it is logged under the given name (a string literal) and only that
 * thread ends.
 */
template <typename Function>
auto guardedThread(const char *name, Function function) {
    return [name, function = std::move(function)]<typename... Args>(Args &&...args) mutable
        requires std::invocable<Function &, Args...>
    {
        try {
            std::invoke(function, std::forward<Args>(args)...);
        } catch (const std::exception &e) {
            sgct::Log::Error(std::format("The {} thread stopped because of an error: {}", name, e.what()));
        } catch (...) {
            sgct::Log::Error(std::format("The {} thread stopped because of an unknown error", name));
        }
    };
}

#endif // GUARDEDTHREAD_H
