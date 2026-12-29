// SPDX-License-Identifier: GPL-3.0-or-later

#include <utils/domepointer.h>
#include <QImage>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace std::chrono_literals;
using namespace DomePointer;

static void checkPointer() {
    const auto check = [](bool ok) {
        if (!ok)
            throw std::runtime_error("Dome pointer check failed");
    };
    State master, node;
    const auto now = State::Clock::now();
    check(master.submit(R"({"mode":"laser","points":[[500,1000]]})", now));
    check(master.current(now + 500ms).mode == Mode::Laser);
    const auto laser = paint(master.current(now));
    check(laser.pixelColor(QPoint(500, 999) - laser.offset()) == QColor(Qt::white));
    check(laser.pixelColor(0, 0).alpha() == 0);
    check(master.current(now + 1100ms).mode == Mode::Off);
    check(!master.submit(R"({"mode":"ring","points":[[0,0]]})"));
    check(!master.submit(R"({"mode":"laser","points":[[500,500],[500,501]]})"));
    check(!master.submit(R"({"mode":"draw","points":[[500,null]]})"));
    check(!master.submit(R"({"mode":"draw","points":[]})"));
    check(!master.submit(R"({"mode":"bad"})"));
    check(!master.submit(std::string(8193, 'x')));
    check(master.submit(R"({"mode":"ring","points":[[500,500]]})"));
    check(master.current().mode == Mode::Ring);
    const auto ring = paint(master.current());
    check(ring.pixelColor(QPoint(500, 500) - ring.offset()).alpha() == 0);
    check(ring.pixelColor(QPoint(550, 500) - ring.offset()).red() == 255);
    check(master.submit(R"({"mode":"draw","points":[[1,500],[500,500],[1000,500]]})", now));
    check(master.current(now + 5s).mode == Mode::Draw);
    check(master.current(now + 7s).mode == Mode::Off);

    std::vector<std::byte> data;
    master.encode(data);
    unsigned int pos = 0;
    node.decode(data, pos);
    check(pos == data.size() && node.current() == master.current());
    const auto stroke = paint(node.current());
    check(stroke.pixelColor(QPoint(250, 500) - stroke.offset()).alpha() == 255);
    data.pop_back();
    pos = 0;
    bool caught = false;
    try {
        node.decode(data, pos);
    } catch (const std::exception &) {
        caught = true;
    }
    check(caught && node.current() == master.current());
    check(master.submit(R"({"mode":"off"})"));
    data.clear();
    master.encode(data);
    pos = 0;
    node.decode(data, pos);
    check(data.size() == 1 && node.current().mode == Mode::Off);
    check(paint(node.current()).isNull());
}

int main() {
    try {
        checkPointer();
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
