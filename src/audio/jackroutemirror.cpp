/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "audio/jackroutemirror.h"
#include "utils/guardedthread.h"

#ifdef JACK_SUPPORT
#include <jack/jack.h>
#include <sgct/sgct.h>
#include <algorithm>
#include <format>
#include <mutex>
#include <set>
#include <string_view>
#include <thread>
#include <vector>
#endif

namespace cplay::audio {

#ifdef JACK_SUPPORT
namespace {

// Copies and frees a list of port names returned by JACK.
std::vector<std::string> takeNames(const char **names) {
    std::vector<std::string> result;
    if (names) {
        for (const char **name = names; *name; ++name)
            result.emplace_back(*name);
        jack_free(names);
    }
    return result;
}

// The full names of a client's audio output ports.
std::vector<std::string> outputPorts(jack_client_t *jack, const std::string &clientName) {
    // jack_get_ports() takes a regular expression.
    std::string pattern = "^";
    for (const char c : clientName) {
        if (std::string_view(".[]{}()*+?^$|\\").find(c) != std::string_view::npos)
            pattern += '\\';
        pattern += c;
    }
    pattern += ':';
    return takeNames(jack_get_ports(jack, pattern.c_str(), JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput));
}

std::set<std::string> connections(jack_client_t *jack, const std::string &portName) {
    jack_port_t *port = jack_port_by_name(jack, portName.c_str());
    if (!port)
        return {};
    const std::vector<std::string> names = takeNames(jack_port_get_all_connections(jack, port));
    return {names.begin(), names.end()};
}

void mirror(const std::string &from, const std::string &to) {
    jack_status_t status{};
    jack_client_t *jack = jack_client_open("cplay-route", JackNoStartServer, &status);
    if (!jack)
        return;
    const std::vector<std::string> sources = outputPorts(jack, from);
    int changes = 0;
    if (!sources.empty()) {
        for (const std::string &target : outputPorts(jack, to)) {
            // "<to>:out_0" follows "<from>:out_0".
            const std::string source = from + target.substr(to.size());
            if (std::find(sources.begin(), sources.end(), source) == sources.end())
                continue;
            const std::set<std::string> wanted = connections(jack, source);
            const std::set<std::string> current = connections(jack, target);
            for (const std::string &port : wanted) {
                if (!current.contains(port) && jack_connect(jack, target.c_str(), port.c_str()) == 0)
                    ++changes;
            }
            for (const std::string &port : current) {
                if (!wanted.contains(port) && jack_disconnect(jack, target.c_str(), port.c_str()) == 0)
                    ++changes;
            }
        }
    }
    jack_client_close(jack);
    if (changes > 0)
        sgct::Log::Info(std::format("JACK: {} now has the connections of {} ({} changed)", to, from, changes));
}

} // namespace
#endif

void mirrorJackConnections(std::string from, std::string to) {
#ifdef JACK_SUPPORT
    // Function-local statics: created after the log, so the worker is joined at exit before
    // the log it may write to is destroyed.
    static std::mutex mutex;
    static std::jthread worker;
    const std::lock_guard<std::mutex> lock(mutex);
    if (worker.joinable())
        worker.join();
    worker = std::jthread(guardedThread("JACK connection", mirror), std::move(from), std::move(to));
#else
    (void)from;
    (void)to;
#endif
}

} // namespace cplay::audio
