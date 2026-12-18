// SPDX-License-Identifier: GPL-3.0-or-later

#include "utils/syncframe.h"
#include "utils/syncrequest.h"
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using Bytes = std::vector<std::byte>;
using sgct::serializeObject;

void check(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}

// A position, a conditional command and the layer section of a sync frame.
Bytes packet(double position, bool seek, int command, bool replace, bool full, int delta) {
    Bytes data;
    serializeObject(data, position);
    serializeObject(data, seek);
    serializeObject(data, command != 0);
    if (command)
        serializeObject(data, command);
    serializeObject(data, replace);
    serializeObject(data, false); // preload
    serializeObject(data, delta < 0 ? 0 : 1);
    if (delta >= 0) {
        serializeObject(data, uint32_t{42});
        if (replace) {
            serializeObject(data, full);
            serializeObject(data, 7);
        }
        serializeObject(data, 1);
        data.push_back(static_cast<std::byte>(delta));
    }
    return data;
}

void testPublishing() {
    cplay::sync::SyncRequest request;
    check(!request.consume(), "unexpected initial request");
    request.request();
    check(request.consume(), "missed structural update");
    // The encoder has claimed its snapshot. A GUI edit before the end of
    // this frame must still send on the next frame, including its repeats.
    std::thread gui([&] { request.request(2); });
    gui.join();
    check(request.pending() && request.consume() && request.consume() && request.consume()
          && !request.pending(), "lost or repeated a concurrent update");
    request.request(1);
    request.clear();
    check(!request.consume(), "cleared update was still pending");
}

void testBatch() {
    auto& shared = sgct::SharedData::instance();
    const auto renderThread = std::this_thread::get_id();
    double position = 0;
    bool seek = false;
    bool pending = false;
    int command = 0;
    std::vector<cplay::sync::LayerFrame> frames;
    shared.setDecodeFunction([&](const Bytes& data) {
        check(std::this_thread::get_id() == renderThread, "decoded off render thread");
        unsigned int pos = 0;
        cplay::sync::readPosition(data, pos, position, seek);
        if (cplay::sync::readCommand(data, pos, pending))
            sgct::deserializeObject(data, pos, command);
        check(cplay::sync::readLayerFrame(data, pos, frames), "invalid layer frame");
        check(pos == data.size(), "conditional command misaligned frame");
    });

    auto send = [&](Bytes data) {
        shared.setEncodeFunction([data] { return data; });
        shared.encode();
        auto payload = shared.dataBlock().subspan(sgct::Network::HeaderSize);
        std::thread receiver([&] { shared.storeReceivedData(payload); });
        receiver.join();
    };
    send(packet(1, false, 12, true, true, 1));
    send(packet(6, true, 0, false, false, 2));
    send(packet(2, false, 0, true, false, 0));
    check(frames.empty(), "decoded before drain");
    shared.decodeReceivedData();
    check(seek && position == 6, "sample overwrote pending seek");
    check(pending && command == 12, "command dropped");
    send(packet(8, true, 21, false, false, 3)); // allows SGCT to recycle a buffer
    check(frames.size() == 3 && frames[0].packets.at(0).full &&
          !frames[1].replacesList && frames[2].replacesList &&
          !frames[2].packets.at(0).full, "lost layer changes");
    const int expected[] = { 1, 2, 0 };
    for (size_t i = 0; i < frames.size(); ++i) {
        const auto& layer = frames[i].packets.at(0);
        check(layer.id == 42 && layer.payload == Bytes{static_cast<std::byte>(expected[i])},
              "layer payload lost or reordered");
    }
    frames.clear();
    check(std::exchange(seek, false) && std::exchange(pending, false), "missing command");
    send(packet(9, true, 22, true, false, -1));
    shared.decodeReceivedData();
    check(seek && position == 9 && pending && command == 22, "last command did not win");
    check(frames.size() == 2 && frames.back().replacesList && frames.back().packets.empty(),
          "lost empty replacement");
    frames.clear();
    seek = pending = false;
    shared.decodeReceivedData();
    check(frames.empty() && !seek && !pending, "empty draw replayed commands");
    send(packet(10, false, 0, false, false, -1));
    shared.decodeReceivedData();
    check(position == 10 && !seek && !pending, "ordinary samples did not resume");

    auto truncated = packet(0, false, 0, true, true, 1);
    truncated.pop_back();
    unsigned int pos = sizeof(double) + 2 * sizeof(bool);
    frames.clear();
    check(!cplay::sync::readLayerFrame(truncated, pos, frames) && frames.empty(),
          "staged incomplete layer list");
}
} // namespace

int main() {
    try {
        testPublishing();
        testBatch();
        sgct::SharedData::destroy();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
