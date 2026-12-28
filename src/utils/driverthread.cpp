/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "driverthread.h"

#include <sgct/opengl.h>

#include <cstdlib>
#include <string_view>

void avoidDriverThread() {
    const auto *vendor = reinterpret_cast<const char *>(glGetString(GL_VENDOR));
    const char *keep = std::getenv("CPLAY_DRIVER_THREAD");
    if (!vendor || std::string_view(vendor).find("NVIDIA") == std::string_view::npos
        || (keep && std::string_view(keep) == "1") || !glDebugMessageControl)
        return;
    if (glIsEnabled(GL_DEBUG_OUTPUT))
        return; // someone wants the messages
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_FALSE);
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
}
