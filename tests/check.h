// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <iostream>

// Keep checks active in release builds. Returning from main also cleans up temporary files.
#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << __FILE__ << ':' << __LINE__ << ": failed: " #expr << '\n'; \
        return 1; \
    } \
} while (false)
