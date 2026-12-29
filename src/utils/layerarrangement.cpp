// SPDX-License-Identifier: GPL-3.0-or-later
#include "layerarrangement.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace cplay::arrangement {

std::vector<Plane> arrange(const std::vector<double> &aspects, const Options &o) {
    constexpr double rad = std::numbers::pi / 180.0;
    constexpr double maxCm = 100000;
    const int count = static_cast<int>(aspects.size());
    const bool circle = o.layout == Layout::Circle;
    const bool focus = o.layout == Layout::Focus;
    const double span = circle ? 360 : o.span;
    if (count < 2 || o.layout < Layout::Arc || o.layout > Layout::Focus
        || !(span > 0 && span <= 360) || !(o.distance > 0 && o.distance <= maxCm)
        || !(o.gap >= 0 && o.gap < 180) || !(std::abs(o.elevation) < 90)
        || !std::isfinite(o.centre) || o.columns < 1 || (focus && (o.focus < 0 || o.focus >= count))
        || !std::all_of(aspects.begin(), aspects.end(), [](double a) { return std::isfinite(a) && a > 0; }))
        return {};

    const int cols = o.layout == Layout::Grid ? std::min(count, o.columns) : count;
    const int rows = (count + cols - 1) / cols;
    const int middle = (cols - 1) / 2;
    std::vector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    if (focus) {
        order.erase(order.begin() + o.focus);
        order.insert(order.begin() + middle, o.focus);
    }
    if (o.reverse)
        std::reverse(order.begin(), order.end());
    const int anchor = o.reverse ? cols - 1 - middle : middle;

    // Find a common dimension in cm. Fit actual projected edges, so a portrait
    // and a landscape image can sit next to each other without either stretching.
    std::vector<Plane> planes(count);
    std::vector<double> widths(cols);
    auto fit = [&](double size) {
        double tallest = 0;
        for (int i = 0; i < count; ++i) {
            const double length = size * (focus && i == o.focus ? 1.75 : 1);
            const double w = o.equalWidth ? length : length * aspects[i];
            const double h = o.equalWidth ? length / aspects[i] : length;
            if (w > maxCm || h > maxCm)
                return false;
            planes[i] = {0, 0, w, h};
            tallest = std::max(tallest, h);
        }
        const double halfHeight = std::atan2(tallest / 2, o.distance) / rad;
        const double pitch = 2 * halfHeight + o.gap;
        if (std::abs(o.elevation) + (rows - 1) * pitch / 2 + halfHeight >= 90)
            return false;

        std::fill(widths.begin(), widths.end(), 0.0);
        for (int pos = 0; pos < count; ++pos) {
            Plane &p = planes[order[pos]];
            p.elevation = o.elevation + ((rows - 1) / 2.0 - pos / cols) * pitch;
            // The edge nearest the pole subtends the widest angle in azimuth.
            const double tilt = std::abs(p.elevation) * rad;
            const double depth = o.distance * std::cos(tilt) - p.height / 2 * std::sin(tilt);
            const double angle = 2 * std::atan2(p.width / 2, depth) / rad;
            double &column = widths[pos % cols];
            column = std::max(column, angle);
        }

        const int gaps = circle ? cols : cols - 1;
        const double used = std::accumulate(widths.begin(), widths.end(), gaps * o.gap);
        if (used > span)
            return false;
        // The small remainder can be significant when a height or size limit binds.
        const double gap = circle ? o.gap + (span - used) / cols : o.gap;
        double start = -used / 2;
        if (circle)
            start = -widths.front() / 2;
        else if (focus) {
            start = -std::accumulate(widths.begin(), widths.begin() + anchor, anchor * gap)
                    - widths[anchor] / 2;
            if (-start > span / 2 || start + used > span / 2)
                return false;
        }
        for (int col = 0; col < cols; ++col) {
            const double az = std::remainder(o.centre + start + widths[col] / 2, 360.0);
            for (int pos = col; pos < count; pos += cols)
                planes[order[pos]].azimuth = az;
            start += widths[col] + gap;
        }
        return true;
    };

    // Angular width is nonlinear in size, especially for pitched planes.
    double small = 0, large = maxCm;
    for (int i = 0; i < 48; ++i) {
        const double size = (small + large) / 2;
        if (fit(size))
            small = size;
        else
            large = size;
    }
    if (small < 0.01 || !fit(small))
        return {};
    return planes;
}

} // namespace cplay::arrangement
