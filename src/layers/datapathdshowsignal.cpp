/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "datapathdshowsignal.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dshow.h>
#include <DGC133ST.h>

#ifdef __MINGW32__
// MinGW's __uuidof needs the interface's GUID declared; the SDK's MIDL header only does that for MSVC.
__CRT_UUID_DECL(IVisionUser, 0x18ae65db, 0xe8b0, 0x4e4f, 0xa7, 0x2a, 0x10, 0x8a, 0x15, 0x1e, 0xb5, 0x07)
#endif

namespace DatapathDShowSignal {

IUnknown* query(IBaseFilter* filter) {
    IVisionUser* vision = nullptr;
    if (!filter || FAILED(filter->QueryInterface(__uuidof(IVisionUser), reinterpret_cast<void**>(&vision))))
        return nullptr;
    return vision;
}

int poll(IUnknown* vision) {
    if (!vision)
        return -1;
    unsigned long type = VISION_NOSIGNAL;
    if (FAILED(static_cast<IVisionUser*>(vision)->get_SignalType(&type)))
        return -1;
    return type == VISION_NOSIGNAL || type == VISION_INVALID ? 0 : 1;
}

} // namespace DatapathDShowSignal
