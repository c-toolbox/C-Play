/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <QMap>
#include <QSet>
#include <QString>
#include <QVariantMap>
#include <QVector>

namespace cplay::rehearsal {

// Absolute show times include the operator's waits. Animation time stops during a
// wait, while media, lighting and any outgoing slide keep their own clocks.
struct SlideClock {
    int slide = -1;
    qint64 start = 0;
    int intro = 0;
    int hold = 0;
    int wait = 0;
    QVector<int> steps;
    qint64 timeOf(int localMs, bool afterClick = true) const;
    qint64 holdStart() const { return timeOf(intro); }
    qint64 end() const { return holdStart() + hold; }
    int animationTime(qint64 showMs, int *waitingStep = nullptr) const;
};

QVector<SlideClock> schedule(const QVariantList &slides, int manualHoldMs, int clickWaitMs);

struct MediaTime {
    double seconds;
    bool paused;
    bool lengthKnown;
};
MediaTime mediaTime(qint64 elapsedMs, double duration, double in, double out, bool loop);

// Only interprets cue data. No player, socket, HTTP client or timer is involved.
struct Cues {
    QMap<QString, qint64> scenes;
    QSet<QString> sceneNames;
    QSet<QString> servers;
    bool replacedScenes = false;
    int lightingCues = 0;
    int unmodelled = 0;
    bool hasPlayer = false;
    bool playing = false;
    bool positionKnown = true;
    double position = 0;
    double speed = 1;
    qint64 lastMs = 0;
    QString source;
    QString section;

    void rest(int method, const QString &url, qint64 at);
    void control(const QString &operation, const QString &parameter, qint64 at);
    double positionAt(qint64 at) const;
};

} // namespace cplay::rehearsal
