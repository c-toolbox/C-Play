// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "../../data/images/filetypes/ids.h"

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

} // namespace DocumentTypes
