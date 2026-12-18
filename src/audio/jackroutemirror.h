/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPLAY_JACKROUTEMIRROR_H
#define CPLAY_JACKROUTEMIRROR_H

#include <string>

namespace cplay::audio {

// The two main video players keep fixed JACK client names ("cplay-main" and "cplay-main-b"),
// so patchbay connections stay stable, but they swap roles at every crossfade. This connects
// the output ports of client `to` to exactly what the same-named ports of client `from` are
// connected to, so routing made for the player on air also applies to the one taking over.
// Ports of `to` without a counterpart in `from` keep their connections.
//
// Runs on a worker thread, because each JACK call waits for the server; a new request waits
// for the previous one to finish. Does nothing without JACK support, when no JACK server runs,
// or when `from` has no ports (its audio does not go through JACK).
void mirrorJackConnections(std::string from, std::string to);

} // namespace cplay::audio

#endif // CPLAY_JACKROUTEMIRROR_H
