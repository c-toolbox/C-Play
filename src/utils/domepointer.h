// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string_view>
#include <vector>

class QImage;

// One temporary overlay for the whole dome. Coordinates are in the layer view's
// fisheye disc, centre (500,500), front (500,1000). No presentation edits.
namespace DomePointer {
enum class Mode : uint8_t { Off, Laser, Ring, Draw };
inline constexpr int Size = 1000;
struct Point {
    uint16_t x, y;
    bool operator==(const Point &) const = default;
};
struct Mark {
    Mode mode = Mode::Off;
    std::vector<Point> points;
    bool operator==(const Mark &) const = default;
};

// A tightly cropped RGBA image with its position in the disc in QImage::offset().
QImage paint(const Mark &mark);

class State {
public:
    using Clock = std::chrono::steady_clock;
    static State &instance();
    bool submit(std::string_view json, Clock::time_point now = Clock::now());
    Mark current(Clock::time_point now = Clock::now()) const;
    void encode(std::vector<std::byte> &data) const;
    void decode(const std::vector<std::byte> &data, unsigned int &pos);

private:
    bool publish(Mark mark, Clock::time_point now);
    mutable std::mutex m_mutex;
    Mark m_mark;
    Clock::time_point m_expires{};
};
} // namespace DomePointer
