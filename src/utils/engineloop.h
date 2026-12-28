/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ENGINELOOP_H
#define ENGINELOOP_H

/**
 * Runs SGCT's render loop until it ends. An exception in a frame would end the program: it is
 * logged instead, and the loop continues with the next frame. Returns false when errors keep
 * coming and the loop was given up.
 */
bool runEngineLoop();

/**
 * SGCT's handler for GLFW errors throws, which ends the program when GLFW reports a passing
 * problem (such as a monitor or the clipboard that is not available for a moment) during a show.
 * Call when the windows are created: from then on, the errors are only logged.
 */
void logGlfwErrors();

#endif // ENGINELOOP_H
