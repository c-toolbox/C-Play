// SPDX-License-Identifier: GPL-3.0-or-later
#include "utils/layerarrangement.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace cplay::arrangement;

namespace {
void check(bool good, const char *what) {
    if (!good)
        throw std::runtime_error(what);
}
bool close(double a, double b) { return std::abs(a - b) < 1e-6; }

double halfWidth(const Plane &p, double distance) {
    constexpr double rad = std::numbers::pi / 180;
    const double e = std::abs(p.elevation) * rad;
    return std::atan2(p.width / 2, distance * std::cos(e) - p.height * std::sin(e) / 2) / rad;
}

void testLayouts() {
    Options o;
    const std::vector<double> sources{16. / 9, 0.6, 1};
    const auto arc = arrange(sources, o);
    check(arc.size() == sources.size(), "arc missing");
    for (size_t i = 0; i < arc.size(); ++i) {
        const auto &p = arc[i];
        check(close(p.height, arc[0].height) && close(p.width / p.height, sources[i]), "mixed aspects");
        const double left = p.azimuth - halfWidth(p, o.distance);
        const double previous = i ? arc[i-1].azimuth + halfWidth(arc[i-1], o.distance) + o.gap : -o.span / 2;
        check(close(left, previous), "arc edge gap");
    }
    check(close(arc.back().azimuth + halfWidth(arc.back(), o.distance), o.span / 2), "span");
    o.reverse = true;
    o.distance *= 2;
    const auto reversed = arrange(sources, o);
    check(reversed.size() == 3 && close(reversed[0].azimuth, -arc[0].azimuth)
        && close(reversed[0].height, 2 * arc[0].height), "reverse and distance");
    o.equalWidth = true;
    const auto widths = arrange(sources, o);
    check(widths.size() == 3 && close(widths[0].width, widths[1].width)
        && close(widths[1].width / widths[1].height, sources[1]), "equal widths");

    o = {};
    o.layout = Layout::Circle;
    o.centre = 170;
    const auto circle = arrange(std::vector<double>(6, 1.77), o);
    check(circle.size() == 6 && close(circle[0].azimuth, 170) && close(circle[1].azimuth, -130), "wrap");
    check(close(circle.front().azimuth - circle.back().azimuth - 2 * halfWidth(circle[0], o.distance), o.gap),
          "circle seam");

    o.layout = Layout::Grid;
    o.centre = 0;
    o.columns = 2;
    const auto grid = arrange(sources, o);
    check(grid.size() == 3 && grid[0].elevation > grid[2].elevation
          && close(grid[0].azimuth, grid[2].azimuth) && close(grid[0].elevation, grid[1].elevation)
          && close(grid[0].elevation + grid[2].elevation, 2 * o.elevation), "partial last row");
    o.columns = 1;
    check(arrange(sources, o).size() == 3, "one column");
    o.layout = Layout::Focus;
    o.focus = 3;
    o.reverse = true;
    const auto focus = arrange({1, 1, 1, 1}, o);
    check(focus.size() == 4 && close(focus[3].azimuth, o.centre)
          && focus[3].height > focus[0].height && focus[0].azimuth > focus[1].azimuth, "even focus");
    check(arrange(sources, o).empty(), "invalid focus");

    o = {};
    o.span = 6;
    check(arrange(sources, o).empty(), "gaps fill span");
    o = {};
    check(arrange({1}, o).empty() && arrange({1, 0}, o).empty(), "missing or invalid sources");
    check(arrange({1, std::numeric_limits<double>::quiet_NaN()}, o).empty(), "non-finite aspect");
    o.distance = 0;
    check(arrange(sources, o).empty(), "zero distance");
    o = {};
    o.layout = Layout::Circle;
    o.gap = 40;
    check(arrange(std::vector<double>(9, 1), o).empty(), "seam must also fit a gap");
    o = {};
    o.layout = Layout::Grid;
    o.elevation = 89;
    check(arrange(sources, o).empty(), "pitch through pole");
}
}

int main() {
    try {
        testLayouts();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
