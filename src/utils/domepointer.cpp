// SPDX-License-Identifier: GPL-3.0-or-later

#include "domepointer.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <sgct/shareddata.h>
#include <stdexcept>

namespace DomePointer {
constexpr int MaxPoints = 256;

QImage paint(const Mark &mark) {
    if (mark.mode == Mode::Off || mark.points.empty())
        return {};
    QPolygon line;
    for (const auto p : mark.points)
        line.append(QPoint(p.x, p.y));
    const auto bounds = line.boundingRect().adjusted(-60, -60, 60, 60).intersected(QRect(0, 0, Size, Size));
    QImage image(bounds.size(), QImage::Format_RGBA8888);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(-bounds.topLeft());
    const QPoint centre = line.first();
    if (mark.mode == Mode::Laser) {
        QRadialGradient glow(centre, 23);
        glow.setColorAt(0, Qt::white);
        glow.setColorAt(0.24, Qt::white);
        glow.setColorAt(0.32, QColor(255, 39, 77));
        glow.setColorAt(0.5, QColor(255, 0, 48));
        glow.setColorAt(1, QColor(100, 0, 0, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawEllipse(centre, 23, 23);
    } else {
        for (const int width : {12, 6}) {
            painter.setPen(QPen(width == 12 ? QColor(0, 0, 0, 180) : QColor(255, 218, 68),
                                width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            if (mark.mode == Mode::Ring)
                painter.drawEllipse(centre, 50, 50);
            else if (line.size() == 1)
                painter.drawPoint(centre);
            else
                painter.drawPolyline(line);
        }
    }
    painter.end();
    image.setOffset(bounds.topLeft());
    return image;
}

State &State::instance() {
    static State state;
    return state;
}

bool State::submit(std::string_view json, Clock::time_point now) {
    if (json.size() > 8192)
        return false;
    const auto body = QJsonDocument::fromJson(QByteArray::fromRawData(json.data(), json.size())).object();
    const auto mode = body.value(QStringLiteral("mode")).toString();
    if (mode == u"off")
        return publish({}, now);
    Mark mark;
    if (mode == u"laser")
        mark.mode = Mode::Laser;
    else if (mode == u"ring")
        mark.mode = Mode::Ring;
    else if (mode == u"draw")
        mark.mode = Mode::Draw;
    else
        return false;
    const auto points = body.value(QStringLiteral("points")).toArray();
    if (points.size() > MaxPoints)
        return false;
    for (const auto &entry : points) {
        const auto xy = entry.toArray();
        if (xy.size() != 2)
            return false;
        const int x = xy[0].toInt(-1), y = xy[1].toInt(-1);
        if (x < 0 || x > Size || y < 0 || y > Size)
            return false;
        mark.points.push_back({static_cast<uint16_t>(x), static_cast<uint16_t>(y)});
    }
    return publish(std::move(mark), now);
}

bool State::publish(Mark mark, Clock::time_point now) {
    if (mark.mode > Mode::Draw || (mark.mode == Mode::Off) != mark.points.empty()
        || (mark.mode != Mode::Draw && mark.points.size() > 1))
        return false;
    for (const auto &p : mark.points) {
        const double x = p.x - 500, y = p.y - 500;
        if (x * x + y * y > 501 * 501) // allow for rounding on the rim
            return false;
    }
    const std::lock_guard lock(m_mutex);
    // Expire even if the browser disappears or the master stops sending frames.
    m_expires = now + (mark.mode == Mode::Draw ? std::chrono::seconds(6) : std::chrono::seconds(1));
    m_mark = std::move(mark);
    return true;
}

Mark State::current(Clock::time_point now) const {
    const std::lock_guard lock(m_mutex);
    return now < m_expires ? m_mark : Mark{};
}

// Full state so dropped frames and nodes joining mid-stroke need no history.
// A single byte while the pointer is off.
void State::encode(std::vector<std::byte> &data) const {
    const auto mark = current();
    sgct::serializeObject(data, mark.mode);
    if (mark.mode != Mode::Off) {
        sgct::serializeObject(data, static_cast<uint16_t>(mark.points.size()));
        for (const auto p : mark.points)
            sgct::serializeObject(data, p);
    }
}

void State::decode(const std::vector<std::byte> &data, unsigned int &pos) {
    Mark mark;
    sgct::deserializeObject(data, pos, mark.mode);
    if (mark.mode != Mode::Off) {
        uint16_t count = 0;
        sgct::deserializeObject(data, pos, count);
        if (count > MaxPoints)
            throw std::runtime_error("Dome pointer stroke too long");
        mark.points.resize(count);
        for (auto &p : mark.points)
            sgct::deserializeObject(data, pos, p);
    }
    if (!publish(std::move(mark), Clock::now()))
        throw std::runtime_error("Invalid dome pointer");
}
} // namespace DomePointer
