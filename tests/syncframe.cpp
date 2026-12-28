// SPDX-License-Identifier: GPL-3.0-or-later

#include "utils/catchup.h"
#include "utils/noderejoin.h"
#include "utils/sharedvalue.h"
#include "utils/syncframe.h"
#include "utils/syncrequest.h"
#include "utils/syncversion.h"
#include <atomic>
#include <cmath>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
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

void testVideoMix() {
    using namespace cplay::sync;
    MainVideoMix master, node;
    auto deliver = [&](bool newLoad = false) {
        Bytes data;
        writeVideoMix(data, master);
        check(!master.dirty, "prepare payload was not consumed");
        MainVideoMix frame;
        unsigned int pos = 0;
        check(readVideoMix(data, pos, frame) && pos == data.size(), "misaligned video mix");
        node.receive(std::move(frame), newLoad);
        return data;
    };

    master.prepareId = 8;
    master.seekFromId = 7;
    master.loadedFile = "movie.mp4";
    master.nodeMediaMap = "{}";
    master.audioTrackFile = "audio.wav";
    master.audioId = 2;
    master.position = 2.75;
    master.dirty = true;
    auto payload = deliver();
    check(deliver().size() < payload.size(), "standby was resent without a change");
    check(node.dirty && node.prepareId == 8 && node.seekFromId == 7 &&
          node.loadedFile == master.loadedFile && node.nodeMediaMap == master.nodeMediaMap &&
          node.position == 2.75 && node.audioId == 2 && node.audioTrackFile == master.audioTrackFile,
          "ordinary frame erased the queued prepare");

    master.prepareId = 0;
    master.takeId = 8;
    master.progress = 0.f;
    deliver(true);
    master.takeId = 0;
    master.progress = .5f;
    deliver();
    check(!node.dirty && !node.prepareId && node.takeId == 8 && node.progress == .5f,
          "fade sample lost the take or replayed a prepare");
    master.progress = 1.f;
    master.prepareId = 9;
    master.dirty = true;
    deliver();
    check(node.takeId == 8 && node.dirty && node.prepareId == 9, "next prepare lost the previous take");
    master.prepareId = 0;
    deliver(true);
    check(!node.takeId && !node.dirty, "regular load inherited an old take or prepare");

    double position = 12.;
    bool seek = true;
    applyPosition(2.75, false, true, position, seek);
    check(!seek && position == 2.75, "old seek carried over to a promoted video");
    applyPosition(4., true, false, position, seek);
    applyPosition(3., false, false, position, seek);
    check(seek && position == 4., "post-take seek lost before draw");

    while (!payload.empty()) {
        payload.pop_back();
        unsigned int pos = 0;
        MainVideoMix incomplete;
        check(!readVideoMix(payload, pos, incomplete), "accepted truncated prepare");
    }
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
void testRejoin() {
    using namespace cplay::sync;
    RejoinTracker tracker;
    const auto waiting = [&](bool first, bool second) {
        tracker.update({ { 20401, 1, first }, { 20402, 3, second } });
        return tracker.waiting();
    };
    using Ports = std::set<int>;

    tracker.dataConnected(1);
    tracker.dataConnected(3);
    check(waiting(true, true).empty(), "nodes that start with the show are not rejoining");
    check(waiting(true, false).empty(), "a lost node needs nothing");
    check(waiting(true, true) == Ports{ 20402 }, "missed a relaunched node");
    check(waiting(true, true) == Ports{ 20402 }, "forgot a node before its state was sent");
    tracker.sent();
    check(waiting(true, true).empty(), "state was sent twice");
    // The new process connected before a frame saw that the old one was gone.
    tracker.dataConnected(3);
    check(waiting(true, true) == Ports{ 20402 }, "missed a node replaced between two frames");
    check(waiting(true, false).empty(), "a node that is lost again still waits");
    waiting(false, false);
    check(waiting(true, true) == Ports{ 20401, 20402 }, "missed one of two relaunched nodes");

    ShowFiles files{ 7, "movie.mp4", "{}", "overlay.png", "bg.png", "", true, "{\"entries\":[]}", "none.png", "" };
    Bytes data;
    writeShowFiles(data, { 20401, 20402 }, files);
    std::vector<int> ports;
    ShowFiles read;
    unsigned int pos = 0;
    check(readShowFiles(data, pos, ports, read) && pos == data.size(), "misaligned show files");
    check(ports == std::vector<int>{ 20401, 20402 } && read.loadFileId == 7 && read.loadedFile == files.loadedFile &&
          read.nodeMediaMap == "{}" && read.overlayFile == files.overlayFile && read.bgImageFile == files.bgImageFile &&
          read.fgImageFile.empty() && read.multiVideoEnabled && read.multiVideoConfig == files.multiVideoConfig &&
          read.noSignalImageCapture == "none.png" && read.noSignalImageDirectShow.empty(), "wrong show files");
    while (!data.empty()) {
        data.pop_back();
        pos = 0;
        check(!readShowFiles(data, pos, ports, read), "accepted truncated show files");
    }
    writeShowFiles(data, {}, files);
    pos = 0;
    check(data.size() == sizeof(int) && readShowFiles(data, pos, ports, read) && ports.empty() && pos == data.size(),
          "ordinary frames carry show files");
}

void testLeads() {
    using namespace cplay::sync;
    const Leads leads{ { 0, 0.4 }, { 17, -0.033 } };
    auto packet = leadPacket(2, leads);
    int node = 0;
    Leads read;
    check(parseLeadPacket(packet, node, read) && node == 2 && read == leads, "wrong lead packet");
    while (!packet.empty()) {
        packet.pop_back();
        check(!parseLeadPacket(packet, node, read), "accepted a truncated lead packet");
    }
    const std::string json = R"({"v":1,"kind":"nodestate"})";
    check(!parseLeadPacket(std::as_bytes(std::span(json)), node, read), "took another message for leads");

    NodeLeads nodes;
    check(nodes.latest(10.).empty(), "leads without a report");
    nodes.set(1, { { 0, 0.40 }, { 17, 0.1 } }, 10.);
    nodes.set(2, { { 0, 0.37 } }, 10.);
    nodes.set(3, { { 0, 1.90 } }, 10.);
    const Leads latest = nodes.latest(10.2);
    check(latest.size() == 2 && latest.at(0) == 0.40 && latest.at(17) == 0.1, "wrong median of the nodes");
    nodes.set(1, { { 0, 0.2 } }, 11.5);
    check(nodes.latest(11.6) == Leads{ { 0, 0.2 } }, "used an old report");
}

// A player that needs seekTime to show the picture it sought to.
struct Player {
    double position = 0., seekDone = 0., now = 0.;
    bool paused = false;
    cplay::sync::CatchUp catchUp;
    int seeks = 0;

    void frame(double master, bool masterPaused, double seekTime, double end = 0., double frameTime = 1. / 30.) {
        using Action = cplay::sync::CatchUp::Action;
        const double step = 1. / 60.;
        now += step;
        if (!paused && now >= seekDone)
            position += step;
        cplay::sync::CatchUp::State state;
        state.master = master;
        state.masterPaused = masterPaused;
        state.position = position;
        state.seeking = now < seekDone;
        state.end = end;
        state.frame = frameTime;
        switch (catchUp.step(state)) {
        case Action::Seek:
            position = catchUp.target();
            paused = true;
            seekDone = now + seekTime;
            ++seeks;
            break;
        case Action::Play:
            paused = false;
            break;
        default:
            break;
        }
    }
};

void testCatchUp() {
    const double step = 1. / 60.;
    // Fast, slower than the first lead, and so slow that it needs several attempts.
    for (const double seekTime : { 0.1, 1.5, 3. }) {
        Player player;
        player.catchUp.start();
        double master = 40.;
        for (int i = 0; i < 60 * 30 && player.catchUp.active(); ++i)
            player.frame(master += step, false, seekTime);
        check(!player.catchUp.active() && !player.paused, "never started to play");
        // It starts a little more than a frame late, on purpose.
        check(std::abs(player.position - master + 1.3 / 30.) < 0.03, "plays at another time than the master");
        check(player.seeks == (seekTime < 1. ? 1 : seekTime < 2. ? 2 : 3), "unexpected number of seeks");
    }

    // A slow film, whose position moves in large steps, does not need more attempts.
    Player film;
    film.catchUp.start();
    for (int i = 0; i < 60 * 5 && film.catchUp.active(); ++i)
        film.frame(40. + std::floor(i / 60. * 12.) / 12., false, 0.1, 0., 1. / 12.);
    check(!film.catchUp.active() && film.seeks == 1, "tried again for a normal frame step");

    // The master is paused: nothing to catch up with.
    Player paused;
    paused.catchUp.start();
    paused.frame(40., true, 0.1);
    check(!paused.catchUp.active() && paused.seeks == 0, "caught up with a paused master");

    // It is paused while the player waits ahead of it: show the master's frame.
    Player held;
    held.catchUp.start();
    held.frame(40., false, 0.1);
    check(held.catchUp.waiting() && held.position > 40.5, "does not wait ahead of the master");
    held.frame(40.2, true, 0.1);
    check(!held.catchUp.active() && held.position == 40.2, "left at another frame than the paused master");

    // The master seeks while the player waits.
    Player sought;
    sought.catchUp.start();
    sought.frame(40., false, 0.1);
    double master = 10.;
    for (int i = 0; i < 60 * 5 && sought.catchUp.active(); ++i)
        sought.frame(master += step, false, 0.1);
    check(!sought.catchUp.active() && std::abs(sought.position - master) < 0.08, "did not follow a seek");

    // Close to the end it waits for the media to loop.
    Player looping;
    looping.catchUp.start();
    looping.frame(59.2, false, 0.1, 60.);
    check(looping.catchUp.active() && !looping.catchUp.waiting() && looping.seeks == 0, "sought past the end");
    looping.frame(0.1, false, 0.1, 60.);
    check(looping.catchUp.waiting() && looping.seeks == 1, "did not catch up after the loop");

    // A player that never gets there plays anyway.
    Player broken;
    broken.catchUp.start();
    master = 0.;
    for (int i = 0; i < 60 * 60 && broken.catchUp.active(); ++i)
        broken.frame(master += step, false, 1000.);
    check(!broken.catchUp.active() && !broken.paused, "stays paused forever");
}

template <typename Read>
bool throws(Read read) {
    try {
        read();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

void testBounds() {
    using sgct::serializeObject;
    using sgct::deserializeObject;
    std::vector<std::byte> data;
    serializeObject(data, 1.5);
    serializeObject(data, std::string("name"));
    serializeObject(data, std::vector<int>{1, 2, 3});

    const auto readAll = [](const std::vector<std::byte>& from) {
        unsigned int pos = 0;
        double number = 0.;
        std::string text;
        std::vector<int> values;
        deserializeObject(from, pos, number);
        deserializeObject(from, pos, text);
        deserializeObject(from, pos, values);
        check(number == 1.5 && text == "name" && values == std::vector<int>({1, 2, 3}) && pos == from.size(),
              "does not read what was written");
    };
    readAll(data);
    // Every place where the data can end.
    for (size_t size = 0; size < data.size(); ++size) {
        const std::vector<std::byte> cut(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(size));
        check(throws([&] { readAll(cut); }), "reads past the end");
    }

    // A size that is far too large, and a position behind the end.
    std::vector<std::byte> wrong;
    serializeObject(wrong, uint32_t(0xFFFFFFFF));
    unsigned int pos = 0;
    std::string text;
    std::vector<double> values;
    std::wstring wide;
    check(throws([&] { deserializeObject(wrong, pos, text); }), "a text of 4 GB");
    pos = 0;
    check(throws([&] { deserializeObject(wrong, pos, values); }), "a list of 32 GB");
    pos = 0;
    check(throws([&] { deserializeObject(wrong, pos, wide); }), "a wide text of 8 GB");
    pos = 1000;
    bool flag = false;
    check(throws([&] { deserializeObject(wrong, pos, flag); }), "a position behind the end");
}

void testVersion() {
    using namespace cplay::sync;
    const SyncVersion own{SyncFormat, "2.5.0 Beta 16"};
    std::vector<std::byte> data;
    sgct::serializeObject(data, true);
    writeSyncVersion(data, own);
    sgct::serializeObject(data, 7);
    unsigned int pos = 0;
    bool first = false;
    int last = 0;
    sgct::deserializeObject(data, pos, first);
    check(readSyncVersion(data, pos) == own, "another version than was written");
    sgct::deserializeObject(data, pos, last);
    check(last == 7 && pos == data.size(), "does not continue after the version");

    // Data from before the version was sent.
    std::vector<std::byte> old;
    sgct::serializeObject(old, int64_t(123456789));
    pos = 0;
    check(readSyncVersion(old, pos).format == 0 && pos == 0, "finds a version in old data");
    pos = 0;
    check(readSyncVersion({}, pos).format == 0, "finds a version in no data");

    // The node's report.
    const auto packet = versionPacket(3, own);
    int node = 0;
    SyncVersion reported;
    check(parseVersionPacket(packet, node, reported) && node == 3 && reported == own, "wrong version of a node");
    for (size_t size = 0; size < packet.size(); ++size)
        check(!parseVersionPacket(std::span(packet).first(size), node, reported), "reads half a report");

    NodeVersions versions;
    check(versions.set(3, own) && !versions.set(3, own), "does not see the first report");
    check(versions.set(3, {SyncFormat + 1, "x"}) && versions.get(3)->version == "x", "does not see another version");
    versions.forget(3);
    check(!versions.get(3) && versions.set(3, own), "remembers a node that is gone");
}

void testSharedValue() {
    // One thread changes it while another reads: only whole values may be seen.
    SharedValue<std::string> value(std::string(100, 'a'));
    std::atomic_bool stop = false;
    std::atomic_bool torn = false;
    std::thread reader([&] {
        while (!stop) {
            const std::string text = value;
            torn = torn || (text != std::string(100, 'a') && text != std::string(300, 'b'));
        }
    });
    for (int i = 0; i < 100000; ++i)
        value = i % 2 ? std::string(100, 'a') : std::string(300, 'b');
    stop = true;
    reader.join();
    check(!torn, "half a value");
    check(value.change("c") && !value.change("c") && value.get() == "c", "change() reports wrongly");
    std::vector<std::byte> data;
    sgct::serializeObject(data, value.get());
    SharedValue<std::string> copy;
    unsigned int pos = 0;
    deserializeShared(data, pos, copy);
    check(copy.get() == "c" && pos == data.size(), "does not read what was written");
}
} // namespace

int main() {
    try {
        testPublishing();
        testVideoMix();
        testRejoin();
        testLeads();
        testCatchUp();
        testBatch();
        testBounds();
        testVersion();
        testSharedValue();
        sgct::SharedData::destroy();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
