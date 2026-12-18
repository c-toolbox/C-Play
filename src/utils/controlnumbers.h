// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <cmath>
#include <string>

namespace ControlNumbers {
// Keep the caller's default untouched on invalid or partially numeric input.
inline bool stringToInt(const std::string &str, int &parsedInt) {
    bool ok = false;
    const int value = QString::fromStdString(str).toInt(&ok);
    if (!ok)
        return false;
    parsedInt = value;
    return true;
}

inline bool stringToDouble(const std::string &str, double &parsedDouble) {
    bool ok = false;
    const double value = QString::fromStdString(str).toDouble(&ok);
    if (!ok || !std::isfinite(value))
        return false;
    parsedDouble = value;
    return true;
}
}
