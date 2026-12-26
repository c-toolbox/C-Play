// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "../../data/images/filetypes/ids.h"

#include <QFileInfo>
#include <QMimeDatabase>
#include <QString>

namespace DocumentTypes {

struct Type {
    const char *description;
    const char *iconPath;
    int iconId;
};

inline constexpr Type File{"C-Play File", ":/filetypes/cplayfile.ico", CPLAY_ICON_FILE};
inline constexpr Type Playlist{"C-Play Playlist", ":/filetypes/cplaylist.ico", CPLAY_ICON_PLAYLIST};
inline constexpr Type Presentation{"C-Play Presentation", ":/filetypes/cplaypres.ico", CPLAY_ICON_PRES};
inline constexpr Type Multi{"C-Play Multi-Video Composition", ":/filetypes/cplaymulti.ico", CPLAY_ICON_MULTI};

// Keep the app's document icons and the Explorer associations in sync, including old names.
struct Extension {
    const char *suffix;
    const Type &type;
};

inline constexpr Extension Extensions[] = {
    {"cplayfile", File},
    {"cplaylist", Playlist},
    {"cplaypres", Presentation},
    {"cplaymulti", Multi},
    {"cplay_file", File},
    {"cplay_list", Playlist},
    {"cplay_playlist", Playlist}
};

inline const Type *fromSuffix(const QString &suffix) {
    for (const auto &entry : Extensions) {
        if (suffix.compare(QLatin1String(entry.suffix), Qt::CaseInsensitive) == 0)
            return &entry.type;
    }
    return nullptr;
}

// Video files that can be opened with C-Play from Explorer, each chosen by the user in
// file-associations.exe. They keep their normal icons in the app.
struct VideoFormat {
    const char *suffix;
    const char *description;
};

inline constexpr VideoFormat VideoFormats[] = {
    {"mp4", "MP4 Video"},
    {"m4v", "MP4 Video"},
    {"mov", "QuickTime Video"},
    {"mkv", "Matroska Video"},
    {"webm", "WebM Video"},
    {"avi", "AVI Video"},
    {"mxf", "MXF Video"},
    {"ts", "MPEG Transport Stream"},
    {"m2ts", "MPEG Transport Stream"},
    {"mts", "MPEG Transport Stream"},
    {"mpg", "MPEG Video"},
    {"mpeg", "MPEG Video"},
    {"m2v", "MPEG Video"},
    {"vob", "DVD Video"},
    {"wmv", "Windows Media Video"},
    {"asf", "Windows Media Video"},
    {"flv", "Flash Video"},
    {"ogv", "Ogg Video"},
    {"3gp", "3GPP Video"}
};

inline bool isVideoSuffix(const QString &suffix) {
    for (const auto &format : VideoFormats) {
        if (suffix.compare(QLatin1String(format.suffix), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

// Qt's MIME database names .mxf "application/mxf" and does not know the transport streams
// (.ts is also Qt Linguist and TypeScript, .mts a 3D model), so the suffix counts as well.
inline bool isVideoFile(const QFileInfo &file) {
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(file);
    return mime.name().startsWith(QStringLiteral("video/"))
        || (isVideoSuffix(file.suffix()) && !mime.inherits(QStringLiteral("text/plain")));
}

// Fragment shaders, for Shader layers. ISF files are named .fs or .isf.
inline bool isShaderFile(const QFileInfo &file) {
    const QString suffix = file.suffix().toLower();
    return suffix == QStringLiteral("fs") || suffix == QStringLiteral("isf") || suffix == QStringLiteral("frag")
        || suffix == QStringLiteral("glsl");
}

} // namespace DocumentTypes
