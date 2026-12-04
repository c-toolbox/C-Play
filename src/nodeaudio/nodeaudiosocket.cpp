/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>
#endif

#include "nodeaudiosocket.h"

namespace nodeaudio {

namespace {

constexpr uintptr_t kInvalid = static_cast<uintptr_t>(~static_cast<uintptr_t>(0));

#ifdef _WIN32
using NativeSocket = SOCKET;
int lastSocketError() { return WSAGetLastError(); }
bool isTimeoutError(int e) { return e == WSAETIMEDOUT || e == WSAEWOULDBLOCK; }
#else
using NativeSocket = int;
int lastSocketError() { return errno; }
bool isTimeoutError(int e) { return e == EAGAIN || e == EWOULDBLOCK || e == EINTR; }
#endif

NativeSocket native(uintptr_t s) {
    return static_cast<NativeSocket>(s);
}

bool resolve(const std::string &host, in_addr &out) {
    if (inet_pton(AF_INET, host.c_str(), &out) == 1)
        return true;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo *result = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || !result)
        return false;
    out = reinterpret_cast<const sockaddr_in *>(result->ai_addr)->sin_addr;
    freeaddrinfo(result);
    return true;
}

NativeSocket createUdpSocket() {
    return socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
}

bool validSocket(NativeSocket s) {
#ifdef _WIN32
    return s != INVALID_SOCKET;
#else
    return s >= 0;
#endif
}

} // namespace

UdpSocket::UdpSocket()
    : m_socket(kInvalid) {
#ifdef _WIN32
    WSADATA wsaData;
    m_wsaStarted = (WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
#endif
}

UdpSocket::~UdpSocket() {
    close();
#ifdef _WIN32
    if (m_wsaStarted)
        WSACleanup();
#endif
}

void UdpSocket::setError(const std::string &what) {
    m_lastError = what + " (error " + std::to_string(lastSocketError()) + ")";
}

const std::string &UdpSocket::lastError() const {
    return m_lastError;
}

bool UdpSocket::isOpen() const {
    return m_socket != kInvalid;
}

void UdpSocket::close() {
    if (m_socket == kInvalid)
        return;
#ifdef _WIN32
    closesocket(native(m_socket));
#else
    ::close(native(m_socket));
#endif
    m_socket = kInvalid;
}

bool UdpSocket::openSender(const std::string &host, uint16_t port) {
    close();
    in_addr addr{};
    if (!resolve(host, addr)) {
        m_lastError = "Cannot resolve " + host;
        return false;
    }
    const NativeSocket s = createUdpSocket();
    if (!validSocket(s)) {
        setError("socket() failed");
        return false;
    }
    m_socket = static_cast<uintptr_t>(s);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    dest.sin_addr = addr;
    if (connect(s, reinterpret_cast<const sockaddr *>(&dest), sizeof(dest)) != 0) {
        setError("connect() to " + host + " failed");
        close();
        return false;
    }
    return true;
}

bool UdpSocket::openReceiver(uint16_t port, int receiveBufferBytes, int receiveTimeoutMs) {
    close();
    const NativeSocket s = createUdpSocket();
    if (!validSocket(s)) {
        setError("socket() failed");
        return false;
    }
    m_socket = static_cast<uintptr_t>(s);

    if (receiveBufferBytes > 0)
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char *>(&receiveBufferBytes), sizeof(receiveBufferBytes));
#ifdef _WIN32
    const DWORD timeout = static_cast<DWORD>(receiveTimeoutMs);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
#else
    timeval timeout{};
    timeout.tv_sec = receiveTimeoutMs / 1000;
    timeout.tv_usec = (receiveTimeoutMs % 1000) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
#endif

    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, reinterpret_cast<const sockaddr *>(&local), sizeof(local)) != 0) {
        setError("bind() to UDP port " + std::to_string(port) + " failed");
        close();
        return false;
    }
    return true;
}

bool UdpSocket::send(const void *header, size_t headerLength, const void *payload, size_t payloadLength) {
    if (m_socket == kInvalid)
        return false;
#ifdef _WIN32
    WSABUF buffers[2];
    buffers[0].buf = const_cast<char *>(static_cast<const char *>(header));
    buffers[0].len = static_cast<ULONG>(headerLength);
    buffers[1].buf = const_cast<char *>(static_cast<const char *>(payload));
    buffers[1].len = static_cast<ULONG>(payloadLength);
    DWORD sent = 0;
    if (WSASend(native(m_socket), buffers, payloadLength > 0 ? 2 : 1, &sent, 0, nullptr, nullptr) != 0) {
        setError("WSASend() failed");
        return false;
    }
    return sent == headerLength + payloadLength;
#else
    iovec buffers[2];
    buffers[0].iov_base = const_cast<void *>(header);
    buffers[0].iov_len = headerLength;
    buffers[1].iov_base = const_cast<void *>(payload);
    buffers[1].iov_len = payloadLength;
    msghdr message{};
    message.msg_iov = buffers;
    message.msg_iovlen = payloadLength > 0 ? 2 : 1;
    const ssize_t sent = sendmsg(native(m_socket), &message, 0);
    if (sent < 0) {
        setError("sendmsg() failed");
        return false;
    }
    return static_cast<size_t>(sent) == headerLength + payloadLength;
#endif
}

int UdpSocket::receive(void *buffer, size_t length, std::string *sourceAddress) {
    if (m_socket == kInvalid)
        return -1;
    sockaddr_in from{};
#ifdef _WIN32
    int fromLength = sizeof(from);
    const int received = recvfrom(native(m_socket), static_cast<char *>(buffer), static_cast<int>(length), 0,
                                  reinterpret_cast<sockaddr *>(&from), &fromLength);
#else
    socklen_t fromLength = sizeof(from);
    const int received = static_cast<int>(recvfrom(native(m_socket), buffer, length, 0,
                                                   reinterpret_cast<sockaddr *>(&from), &fromLength));
#endif
    if (received < 0) {
        const int e = lastSocketError();
#ifdef _WIN32
        // A datagram larger than the buffer is not ours; ICMP port unreachable reports are harmless.
        if (e == WSAEMSGSIZE || e == WSAECONNRESET)
            return 0;
#endif
        if (isTimeoutError(e))
            return 0;
        setError("recvfrom() failed");
        return -1;
    }
    if (sourceAddress) {
        char text[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &from.sin_addr, text, sizeof(text));
        *sourceAddress = text;
    }
    return received;
}

} // namespace nodeaudio
