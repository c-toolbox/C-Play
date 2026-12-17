/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MOVIECONTROLLER_H
#define MOVIECONTROLLER_H

#include <QJsonObject>
#include <QObject>
#include <QPointer>

class MpvObject;
class PlayerController;

// Backs the movie view (web/movie_mode), served by the HTTP server at /movie/: the playlist and
// sections state it shows, and cues that load a playlist item at a section or position in one
// step. Lives on the GUI thread; the HTTP server calls it through queued calls.
class MovieController : public QObject {
    Q_OBJECT

public:
    explicit MovieController(PlayerController *player);

    void setMpv(MpvObject *mpv);

    // The playlist, its sections and what plays, sampled into the "movie" event topic. The
    // position is left out, it has its own topic.
    QJsonObject state() const;

    // Loads playlist item itemIdx unless it is the loaded one (-1 keeps the loaded file), then
    // goes to section sectionIdx (-1 leaves the playing section, -2 keeps it) and to position
    // (seconds in the file, < 0 keeps it; applied after the section). play: 1 plays, 0 pauses,
    // -1 leaves it to C-Play (auto play). A new item is positioned once it is loaded.
    // audio selects that audio track of the item (zero-based, as /audiotracks lists them), < 0
    // leaves C-Play's choice; an audio track the file does not have is ignored.
    // Returns false for invalid indices.
    bool cue(int itemIdx, int sectionIdx, double position, int play, int audio = -1);

    int prepare(int index, int section, double position, int audio);
    bool take(int id, int play);
    bool discard(int id);

    // The media file of playlist item itemIdx, or of the loaded file for -1, as mpv opens it.
    // Empty when there is none.
    QString mediaFile(int itemIdx) const;

    // What mpv opens for playlist item itemIdx, for mediaInfo: {media, audio, audioFileAuto}.
    // Empty when there is no such item.
    QJsonObject mediaSource(int itemIdx) const;
    // What C-Play only knows of a file once it is loaded: {tracks, duration}, with tracks the
    // audio tracks as in the audiotracks event topic and duration in seconds (0 when it has
    // none). Opens the file in a silent mpv of its own, so it may take a while: called on the
    // HTTP thread, not the GUI thread. The result is kept per file. Empty when the file could
    // not be opened.
    static QJsonObject mediaInfo(const QJsonObject &source);

    // Cue lists of the movie view (*.cplaycue), kept in the cue list location if set, else in the
    // folder of the open playlist, else in the C-Play file location: {folder, playlist, files: [{name, modified}]}, newest first.
    QJsonObject cueLists() const;
    // The cue list name (without .cplaycue). On failure empty, with error and the HTTP status set.
    QJsonObject loadCueList(const QString &name, QString *error, int *status) const;
    // Saves cueList as name.cplaycue. Returns the error, empty when saved; status as above.
    QString saveCueList(const QString &name, const QJsonObject &cueList, int *status) const;

    // The recently loaded playlists and media files: {playlists: [{path, name}], media: [...]},
    // the newest first.
    QJsonObject recentFiles() const;
    // Loads path in C-Play if it is one of the recent playlists or media files, else false.
    bool openRecentFile(const QString &path);

private:
    QString cueListFolder() const;
    // Empty for a name that is not a plain file name.
    QString cueListPath(const QString &name) const;

    QPointer<PlayerController> m_player;
    QPointer<MpvObject> m_mpv;
    // A cue waiting for its file to load, replaced by the next cue.
    QMetaObject::Connection m_pendingCue;
};

#endif // MOVIECONTROLLER_H
