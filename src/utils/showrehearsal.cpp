/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "showrehearsal.h"

#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace cplay::rehearsal {

qint64 SlideClock::timeOf(int localMs, bool afterClick) const {
    const auto boundary = afterClick ? std::upper_bound(steps.begin(), steps.end(), localMs)
                                     : std::lower_bound(steps.begin(), steps.end(), localMs);
    const auto clicks = boundary - steps.begin();
    return start + localMs + qint64(wait) * clicks;
}

int SlideClock::animationTime(qint64 showMs, int *waitingStep) const {
    if (waitingStep)
        *waitingStep = 0;
    qint64 local = std::max<qint64>(0, showMs - start);
    for (int i = 0; i < steps.size() && local >= steps[i]; ++i) {
        if (local - steps[i] < wait) {
            if (waitingStep)
                *waitingStep = i + 1;
            return steps[i];
        }
        local -= wait;
    }
    return int(std::min<qint64>(intro, local));
}

QVector<SlideClock> schedule(const QVariantList &slides, int manualHoldMs, int clickWaitMs) {
    QVector<SlideClock> result;
    for (int i = 0; i < slides.size(); ++i) {
        const auto info = slides[i].toMap();
        if (info.value(u"skipped"_s).toBool())
            continue;
        SlideClock clock;
        clock.slide = i;
        clock.start = result.isEmpty() ? 0 : result.last().end();
        clock.intro = std::max(1, info.value(u"introMs"_s).toInt());
        clock.hold = info.value(u"autoAdvanceMs"_s).toInt();
        if (clock.hold <= 0)
            clock.hold = std::max(0, manualHoldMs);
        clock.wait = std::max(0, clickWaitMs);
        const auto steps = info.value(u"steps"_s).toList();
        for (const auto &step : steps) {
            if (step.toInt() > 0 && step.toInt() < clock.intro)
                clock.steps.append(step.toInt());
        }
        result.append(clock);
    }
    return result;
}

MediaTime mediaTime(qint64 elapsedMs, double duration, double in, double out, bool loop) {
    const double end = out > in && duration > 0 ? std::min(out, duration) : (out > in ? out : duration);
    const double elapsed = std::max<qint64>(0, elapsedMs) / 1000.0;
    if (end <= 0)
        return {in + elapsed, false, false};
    const double span = end - in;
    if (span <= 0 || (!loop && (elapsed >= span || qFuzzyCompare(elapsed, span))))
        return {end, true, true};
    // Decimal in/out points can put an exact loop boundary a few ulps before
    // the end. In that case the frame at the in point is due.
    if (loop && qFuzzyCompare(elapsed, std::round(elapsed / span) * span))
        return {in, false, true};
    return {in + (loop ? std::fmod(elapsed, span) : elapsed), false, true};
}

void Cues::rest(int method, const QString &url, qint64 at) {
    // Match the POSTs produced by CLuxEditor. Decode only after splitting the path
    // so a slash or a percent sign in a scene name survives the round trip.
    static const QRegularExpression sceneAction(u"/api/scenes/([^/]+)/(apply|unapply|replace)/?$"_s);
    const QUrl endpoint(url);
    const auto match = sceneAction.match(endpoint.path(QUrl::FullyEncoded));
    if (method != 1 || !match.hasMatch()) {
        ++unmodelled;
        return;
    }
    const QString name = QUrl::fromPercentEncoding(match.captured(1).toUtf8());
    const QString action = match.captured(2);
    servers.insert(endpoint.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment
                                     | QUrl::RemoveUserInfo).toString());
    sceneNames.insert(name);
    ++lightingCues;
    if (action == u"replace") {
        replacedScenes = true;
        scenes.clear();
    }
    if (action == u"unapply")
        scenes.remove(name);
    else if (!scenes.contains(name))
        scenes.insert(name, at);
}

double Cues::positionAt(qint64 at) const {
    return position + (playing ? (at - lastMs) / 1000.0 * speed : 0.0);
}

void Cues::control(const QString &operation, const QString &parameter, qint64 at) {
    position = positionAt(at);
    lastMs = at;
    if (operation == u"Play")
        playing = true;
    else if (operation == u"Pause")
        playing = false;
    else if (operation == u"Stop" || operation == u"Rewind") {
        playing = false;
        position = 0;
        positionKnown = true;
    } else if (operation == u"Seek") {
        playing = false;
        position = std::max(0.0, position + parameter.toInt());
    } else if (operation == u"SetPosition") {
        position = std::max(0.0, parameter.toDouble());
        positionKnown = true;
    } else if (operation == u"SetSpeed" && parameter.toDouble() > 0) {
        speed = parameter.toDouble();
    } else if (operation == u"LoadFromPlaylist" || operation == u"LoadFromSections") {
        if (operation == u"LoadFromPlaylist") {
            source = parameter;
            section.clear();
        } else {
            section = parameter;
        }
        playing = false;
        position = 0;
        positionKnown = operation == u"LoadFromPlaylist";
    } else {
        ++unmodelled;
        return;
    }
    hasPlayer = true;
}

} // namespace cplay::rehearsal
