// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>

namespace ListText {
// Same limit as charsPerItem of /layer_states and the TCP commands.
constexpr int MaximumWidth = 4096;

// Pads or shortens title so that it and a suffix of suffixSize bytes fill width bytes together.
// Widths come from remote clients, so any value is valid: 0 or less leaves the title whole, and
// a suffix wider than width leaves no title.
inline void fitTitle(std::string &title, int width, std::size_t suffixSize = 0) {
    if (width <= 0) {
        if (suffixSize > 0)
            title += ' ';
        return;
    }
    const std::size_t total = static_cast<std::size_t>(std::min(width, MaximumWidth));
    const std::size_t room = total > suffixSize ? total - suffixSize : 0;
    if (title.size() < room) {
        title.append(room - title.size(), ' ');
    } else if (room >= 4) {
        title.resize(room - 4);
        title += "... ";
    } else {
        title.resize(room);
    }
}
}
