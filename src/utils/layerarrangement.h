// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

namespace cplay::arrangement {

enum class Layout { Arc, Circle, Grid, Focus };

struct Options {
    Layout layout = Layout::Arc;
    double centre = 0;
    double span = 120;
    double elevation = 15;
    double distance = 740; // cm
    double gap = 3;        // minimum edge gap in degrees
    int columns = 2;
    int focus = 0;
    bool reverse = false;
    bool equalWidth = false;
};

struct Plane {
    double azimuth, elevation;
    double width, height; // cm
};

// The result stays in input order, including for a reversed or focused layout.
// No result if the gaps alone exhaust the available space.
std::vector<Plane> arrange(const std::vector<double> &aspects, const Options &options);

} // namespace cplay::arrangement
