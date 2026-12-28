/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BACKGROUNDTASKS_H
#define BACKGROUNDTASKS_H

#include <functional>

/**
 * Runs the task on a thread of its own that nobody has to wait for, unlike the one of
 * std::async, whose future waits when it is replaced or destroyed. The name (a string literal)
 * is for the log. The task must keep what it uses alive.
 */
void runInBackground(const char *name, std::function<void()> task);

/// Before the program ends: gives the tasks that still run a few seconds to finish.
void waitForBackgroundTasks();

#endif // BACKGROUNDTASKS_H
