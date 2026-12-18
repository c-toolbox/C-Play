// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace ModelUtils {
// The moved row takes its destination, and intervening rows shift one place.
constexpr int rowAfterMove(int row, int from, int to) {
    if (row == from)
        return to;
    if (from < row && row <= to)
        return row - 1;
    if (to <= row && row < from)
        return row + 1;
    return row;
}
}
