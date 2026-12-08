/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STREAMPAGERESOLVER_H
#define STREAMPAGERESOLVER_H

#include <atomic>
#include <string>

// Finds the HLS (.m3u8) or DASH (.mpd) address behind a web player page, so a Stream layer
// can be given the page's URL (e.g. ".../index.html") instead of the manifest URL.
//
// The page is downloaded and searched for manifest addresses: literal ones (absolute,
// relative, JSON-escaped) and ones a script builds from the page's own location, such as
// `${basePath}/stream_live.m3u8`. Same-host scripts the page loads are searched too. Every
// candidate is downloaded and only one that really is a manifest is returned.
//
// The calls block (network) and need a QCoreApplication in the process; they are meant for
// mpv's on_load hook on the layer's mpv thread, never the render or GUI thread.
namespace StreamPageResolver {

// True when the URL could be a web page worth inspecting: http(s), not YouTube (yt-dlp
// handles that), and its file name has a web page extension (.html, .php, ...) or none.
// Media addresses (.m3u8, .mpd, .ts, .mp4, ...) are left to mpv.
bool mayBeWebPage(const std::string& url);

// What a URL turned out to be.
struct PageCheck {
    std::string streamUrl;   // manifest found behind the page (empty when none)
    std::string contentType; // the URL's own content type, lower case without parameters
                             // ("text/html", "video/mp4", ...); empty when none was received
    std::string error;       // why a page gave no stream address, or could not be downloaded
    bool isPage = false;     // an HTML page was downloaded
    bool downloadFailed = false;
};

// Downloads the URL and, when it is an HTML page, looks for the stream address behind it.
// A URL of another content type (e.g. an endless HTTP stream) is only read up to its
// headers. Setting `cancel` (e.g. the layer's mpv thread being stopped) ends the downloads
// within ~100 ms.
PageCheck checkPage(const std::string& url, const std::atomic_bool* cancel = nullptr);

// checkPage() reduced to the manifest URL. `error` is empty when the URL is no web page at
// all (mpv should open it as it is), and says why when it is a page without a stream address
// C-Play could find, or could not be downloaded.
std::string findStreamUrl(const std::string& pageUrl, std::string& error, const std::atomic_bool* cancel = nullptr);

} // namespace StreamPageResolver

#endif // STREAMPAGERESOLVER_H
