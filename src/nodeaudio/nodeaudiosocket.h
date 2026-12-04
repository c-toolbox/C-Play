/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NODEAUDIOSOCKET_H
#define NODEAUDIOSOCKET_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace nodeaudio {

// Minimal IPv4 UDP unicast socket over raw Winsock/BSD sockets, used from the dedicated audio to
// master sender/receiver threads.
class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();

    UdpSocket(const UdpSocket &) = delete;
    UdpSocket &operator=(const UdpSocket &) = delete;

    // Node: sends to host:port (host name or dotted IPv4 address).
    bool openSender(const std::string &host, uint16_t port);
    // Master: receives on port of every interface.
    bool openReceiver(uint16_t port, int receiveBufferBytes, int receiveTimeoutMs);
    void close();
    bool isOpen() const;

    // Sends header + payload as one datagram without copying them together.
    bool send(const void *header, size_t headerLength, const void *payload, size_t payloadLength);
    // Returns the datagram size, 0 on timeout and -1 on error. sourceAddress receives the
    // sender's dotted IPv4 address when not null.
    int receive(void *buffer, size_t length, std::string *sourceAddress = nullptr);

    const std::string &lastError() const;

private:
    void setError(const std::string &what);

    uintptr_t m_socket;
    bool m_wsaStarted = false;
    std::string m_lastError;
};

} // namespace nodeaudio

#endif // NODEAUDIOSOCKET_H
