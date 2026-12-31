// SPDX-License-Identifier: GPL-3.0-or-later

#include "utils/catchup.h"
#include "utils/noderejoin.h"
#include "utils/sharedvalue.h"
#include "utils/syncframe.h"
#include "utils/syncrequest.h"
#include "utils/syncversion.h"
#include <atomic>
#include <chrono>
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
        check(read == leads, "lost the previous lead snapshot on a truncated packet");
    }
    check(parseLeadPacket(leadPacket(2, {}), node, read) && read.empty(), "empty snapshot kept stale leads");
    const std::string json = R"({"v":1,"kind":"nodestate"})";
    check(!parseLeadPacket(std::as_bytes(std::span(json)), node, read), "took another message for leads");

    // Between two positions, and one value from a loop.
    check(std::abs(averageLead({ 0., -0.04, 0., 1.9, -0.04 }) + 0.02) < 1e-9, "wrong average of the leads");

    NodeLeads nodes;
    check(!nodes.hasReports(), "active before a rejoin");
    check(nodes.latest(10.).empty(), "leads without a report");
    nodes.set(1, { { 0, 0.40 }, { 17, 0.1 } }, 10.);
    check(nodes.hasReports(), "ignored the first report");
    nodes.set(2, { { 0, 0.37 } }, 10.);
    nodes.set(3, { { 0, 1.90 } }, 10.);
    const Leads latest = nodes.latest(10.2);
    check(latest.size() == 2 && latest.at(0) == 0.40 && latest.at(17) == 0.1, "wrong median of the nodes");
    nodes.set(1, { { 0, 0.2 } }, 11.5);
    check(nodes.latest(11.6) == Leads{ { 0, 0.2 } }, "used an old report");
    nodes.set(2, { { 17, 0. } }, 12.);
    const auto fresh = nodes.latest(12.6);
    check(!leadFor(fresh, 0) && leadFor(fresh, 17) == 0., "confused a missing lead with zero");
    check(!leadFor(nodes.latest(13.1), 17), "retained an expired layer lead");
    check(!nodes.hasReports(), "still polling after the last report expired");
    nodes.set(3, { { 0, -0.02 } }, 20.);
    check(nodes.hasReports() && nodes.latest(20.1).at(0) == -0.02, "missed a later rejoin");
}

// A player that needs seekTime to show the picture it sought to. Like mpv, it reports its position
// in steps of a frame, and goes on with the next picture a frame after it starts.
struct Player {
    double position = 0., seekDone = 0., now = 0., next = 0.;
    bool paused = false;
    cplay::sync::CatchUp catchUp;
    int seeks = 0;
    bool loops = false; // Starts again at the end. The master can have more pictures.

    void frame(double master, bool masterPaused, double seekTime, double end = 0., double frameTime = 1. / 30.) {
        using Action = cplay::sync::CatchUp::Action;
        now += 1. / 60.;
        if (!paused && now >= next) {
            position += frameTime;
            next += frameTime;
            if (loops && position > end - frameTime / 2.)
                position = 0.;
        }
        cplay::sync::CatchUp::State state;
        state.master = master;
        state.masterPaused = masterPaused;
        state.position = position;
        state.seeking = now < seekDone;
        state.end = end;
        state.pastEnd = loops && master > end - 0.002;
        state.fileLoop = loops;
        state.frame = frameTime;
        state.now = now;
        switch (catchUp.step(state)) {
        case Action::Seek:
            // The first picture from there on.
            position = std::ceil(catchUp.target() / frameTime - 0.1) * frameTime;
            paused = true;
            seekDone = now + seekTime;
            ++seeks;
            break;
        case Action::Wait:
            paused = true;
            break;
        case Action::Play:
            paused = false;
            next = now + frameTime + 0.0005;
            break;
        default:
            break;
        }
    }
};

void testRejoinPicture() {
    using namespace std::chrono_literals;
    cplay::sync::RejoinPicture picture;
    const auto now = std::chrono::steady_clock::time_point{};
    check(picture.canPublish(now), "held an ordinary load");

    // NVDEC can finish opening at zero after video reconfiguration requested
    // picture 22, before mpv processes the seek to that picture.
    picture.load(true);
    picture.requested(22. / 30.);
    picture.restart();
    check(!picture.canPublish(now), "showed picture zero before the rejoin seek");
    picture.seek();
    check(!picture.canPublish(now + 16ms), "published an unfinished seek");
    picture.restart();
    check(picture.canPublish(now + 33ms), "missed the first picture after the seek");
    picture.seek();
    check(picture.canPublish(now + 50ms), "hid the video on a subsequent loop");

    picture.load(true);
    picture.requested(0.);
    check(picture.canPublish(now), "held a rejoin at frame zero");
    picture.load(true);
    picture.requested(.5);
    check(!picture.canPublish(now) && picture.canPublish(now + 1s), "unbounded wait for a missing seek");
    picture.load(true);
    picture.requested(.5);
    picture.load(false);
    check(picture.canPublish(now), "carried a pending seek into another file");
}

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
        check(std::abs(player.position - master) < 0.05, "plays at another time than the master");
        check(player.seeks == (seekTime < 1. ? 1 : seekTime < 2. ? 2 : 3), "unexpected number of seeks");
    }

    // It shows the same pictures as the other nodes, which are a little behind the master.
    for (const double fps : { 12., 24., 25., 30000. / 1001., 30., 50., 60. }) {
        for (const double behind : { 0., 0.005, step, 0.03, 0.05 }) {
            const auto shown = [fps](double time) { return std::floor(time * fps + 1e-6) / fps; };
            Player player;
            player.catchUp.start();
            std::vector<double> leads;
            double lead = 0., late = 0.;
            int drawn = 0;
            for (int i = 0; i < 60 * 5; ++i) {
                const double time = 40.003 + i * step;
                const double other = shown(time - behind);
                leads.push_back(other - shown(time - step)); // The master's position comes a frame later.
                if (leads.size() == 12)
                    lead = cplay::sync::averageLead(std::exchange(leads, {}));
                player.frame(shown(time - step) + lead, false, 0.1, 0., 1. / fps);
                if (player.catchUp.active())
                    continue;
                late += other - player.position;
                ++drawn;
            }
            check(drawn > 200 && std::abs(late / drawn) < 1.1 * step, "shows other pictures than the nodes");
        }
    }

    // A slow film or a time lapse, whose position moves in large steps, does not need more attempts.
    for (const double fps : { 12., 1.5 }) {
        Player film;
        film.catchUp.start();
        for (int i = 0; i < 60 * 5 && film.catchUp.active(); ++i)
            film.frame(40. + std::floor(i / 60. * fps) / fps, false, 0.1, 0., 1. / fps);
        check(!film.catchUp.active() && film.seeks == 1, "tried again for a normal frame step");
    }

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
    check(!held.catchUp.active() && std::abs(held.position - 40.2) < 1e-6,
          "left at another frame than the paused master");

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

    // A loop or a section can be too short for that. Then it plays on, and follows like the others.
    for (const double end : { 0.5, 1., 1.5 }) {
        Player small;
        small.catchUp.start();
        small.frame(0.2, false, 0.1, end);
        check(!small.catchUp.active() && !small.paused && small.seeks == 0, "never ends in a short loop");
    }
    cplay::sync::CatchUp section;
    section.start();
    section.step({ .master = 60.2, .start = 60., .end = 61. });
    check(!section.active(), "never ends in a short section");
    section.start();
    section.step({ .master = 70., .start = 60., .end = 71. });
    check(section.active() && !section.waiting(), "does not wait for a long section to loop");

    // At 5 fps the first available picture of this section is 60.200. The latest
    // position with room for a seek is 60.170, so another turn cannot help.
    using CatchUp = cplay::sync::CatchUp;
    section.start();
    for (int i = 0; i <= 8; ++i) {
        const auto action = section.step({ .master = 60.2 + (i % 8) * .2, .frame = .2,
                                           .start = 60.05, .end = 61.67, .now = i * .2 });
        check(action == CatchUp::Action::None, "sought without a reachable picture");
    }
    check(!section.active(), "missed the seek window again after a section restart");

    // Another node's measured lead can push even the first timestamp past the deadline.
    Player ahead;
    ahead.catchUp.start();
    for (int i = 0; i <= 96; ++i)
        ahead.frame(((i / 2) % 48 + 4) / 30., false, .1, 1.6);
    check(!ahead.catchUp.active() && !ahead.paused && ahead.seeks == 0, "stuck with a positive node lead");

    // If no wrap is observable, the wait must still expire. A new load can try again.
    section.start();
    section.step({ .master = 1.7, .end = 1.8, .now = 10. });
    check(section.active(), "gave up before the next turn");
    section.step({ .master = 1.7, .end = 1.8, .now = 12. });
    check(!section.active(), "repeated timestamps kept catch-up active");
    // The same past the end of a copy that is shorter than the master's file.
    section.start();
    section.step({ .master = 9.5, .end = 9.4, .now = 10. });
    section.step({ .master = 9.6, .end = 9.4, .now = 10.1 });
    check(section.active(), "gave up while the master still plays past the end");
    section.step({ .master = 9.6, .end = 9.4, .now = 11. });
    check(!section.active(), "a master that stands past the end kept catch-up active");
    // The other nodes still determine the target when there is room to seek.
    section.start();
    check(section.step({.master = 4., .end = 9.4, .nodesLead = .125}) == CatchUp::Action::Seek
          && section.target() == 5.125, "ignored the other nodes' lead");
    // Neither a changing lead from other nodes nor repeated timestamps after
    // a small backward step may renew the stall timeout.
    for (bool tail : {false, true}) {
        section.start();
        for (int i = 0; i <= 60; ++i) {
            const double jitter = (i / 12) % 2 * .001;
            section.step({.master = tail ? 9.6 : 9.3 + jitter, .end = 9.4, .now = i / 60.,
                          .nodesLead = jitter, .pastEnd = tail});
            if (i == 12)
                check(section.active() && section.waiting() == tail, "incorrect hold before timeout");
        }
        check(!section.active() && !section.waiting(), "jitter renewed a stalled master's timeout");
    }

    // The local decoder reaches its last picture and wraps a draw later.
    // Check every draw, including the missing tail and the master's restart.
    for (int missing : {3, 18, 40, 90}) {
        section.start();
        const double end = (300 - missing) / 30.;
        for (int i = -16; i < 2 * missing; ++i) {
            const double raw = end + std::floor(i / 2.) / 30.;
            const double local = i < 1 ? std::min(raw, end - 1. / 30.) : 0.;
            const auto action = section.step({.master = raw, .position = local, .end = end,
                                              .now = 10. + i / 60., .pastEnd = i >= 0});
            check(action == (i < 1 ? CatchUp::Action::None : CatchUp::Action::Wait),
                  "cut off the last picture or advanced before the restart");
        }
        // The other nodes have played on at the restart, as they have all pictures.
        const auto release = section.step({.master = 0., .end = end, .now = 10. + missing / 30.,
                                           .nodesLead = -.5 / 30.});
        check(release == CatchUp::Action::Play && !section.active(), "sought ahead instead of restarting");
    }
    // Other nodes with a shorter copy wait for the master's second picture, and are more than a
    // picture behind it from then on. Go on with them, also when they have not told. With sound,
    // the master stays on its first picture for a moment, and all nodes wait for it.
    struct Others {
        std::optional<double> lead;
        bool sound;
    };
    for (const Others others : { Others{ -1.5 / 30., false }, Others{ {}, false }, Others{ -.5 / 30., true } }) {
        for (const double ends : { 1. / 30., 20. }) { // The second picture comes, or never does.
            section.start();
            section.step({ .master = 9.5, .end = 9.4, .now = 10., .pastEnd = true });
            double now = 10.;
            CatchUp::Action action = CatchUp::Action::Wait;
            for (int i = 1; i <= 120 && action == CatchUp::Action::Wait; ++i) {
                now = 10. + i / 60.;
                const double master = i < 15 || ends > 1. ? 0. : ends;
                action = section.step({ .master = master, .end = 9.4, .now = now, .nodesLead = others.lead,
                                        .sound = others.sound });
            }
            check(action == CatchUp::Action::Play && !section.active(), "never went on after the restart");
            check(ends > 1. ? now > 10.9 && now < 11.2 : std::abs(now - 10.25) < .001,
                  "did not go on with the other nodes");
        }
    }
    // At 240 fps the second picture starts less than the seek tolerance after zero.
    section.start();
    section.step({.master = 4.5, .frame = 1. / 240., .end = 4.5, .pastEnd = true});
    check(section.step({.master = 0., .frame = 1. / 240., .end = 4.5, .now = .1, .sound = true})
              == CatchUp::Action::Wait, "released on frame zero at 240 fps");
    check(section.step({.master = 1. / 240., .frame = 1. / 240., .end = 4.5, .now = .2, .sound = true})
              == CatchUp::Action::Play, "missed frame one at 240 fps");

    // A draw can miss the only master picture beyond the local end. NVDEC
    // can still report seeking when it is wrapping from its last picture.
    for (bool missed : {false, true}) {
        for (bool seeking : {false, true}) {
            for (double local : {0., 4.5 - 1. / 60.}) {
                section.start();
                section.step({.master = 4.48, .position = 4.47, .frame = 1. / 60., .end = 4.5, .fileLoop = true});
                if (!missed)
                    section.step({.master = 4.5, .position = 4.5 - 1. / 60., .frame = 1. / 60.,
                                  .end = 4.5, .now = .016, .pastEnd = true, .fileLoop = true});
                const auto action = section.step({.master = 0., .position = local, .seeking = seeking,
                                                  .frame = 1. / 60., .end = 4.5, .now = .033, .fileLoop = true});
                check(action == CatchUp::Action::None && !section.active(), "sought ahead across an aligned wrap");
            }
        }
    }

    // Only a genuinely late node needs to seek. A node a picture from the
    // boundary must play through it even if both players wrap on the same draw.
    for (const int missing : { 1, 3, 18 }) {
        for (const int late : { 0, missing, missing + 1, 8, 25 }) {
            const double end = (300 - missing) / 30.;
            Player node;
            node.loops = true;
            node.catchUp.start();
            double time = end - 1.;
            const auto shown = [](double t) { return std::floor(std::fmod(t, 10.) * 30. + 1e-6) / 30.; };
            node.position = shown(time) - late / 30.;
            node.next = 1. / 30.;
            for (int i = 0; i < 60 * 8; ++i)
                node.frame(shown(time += step), false, 0.1, end);
            check(!node.catchUp.active() && !node.paused, "never went on with a shorter copy");
            if (missing <= 3 && late <= missing + 1)
                check(node.seeks == 0, "jumped ahead at an aligned restart");
            else if (late > missing)
                check(node.seeks == 1, "a late node did not line up");
            check(std::abs(node.position - shown(time)) < .08, "late after the restart");
        }
    }
    // Without room for that in a short loop, it gives up.
    section.start();
    section.step({ .master = 1.5, .position = 1.3, .end = 1.6, .now = 10. });
    section.step({ .master = 1.6, .position = 1.4, .end = 1.6, .now = 10.1, .pastEnd = true });
    check(section.active() && !section.waiting(), "cut off the last pictures");
    check(section.step({ .master = .15, .position = 1.5, .end = 1.6, .now = 10.2 }) == CatchUp::Action::None
          && !section.active(), "kept trying in a short loop");
    // At 1.5 fps a healthy master can repeat its timestamp for more than half a second.
    section.start();
    for (int i = 0; i < 120; ++i) {
        const auto action = section.step({.master = 8. + (i / 40) / 1.5, .frame = 1. / 1.5,
                                          .end = 8., .now = i / 60., .pastEnd = true});
        check(action == CatchUp::Action::Wait, "gave up between low-rate pictures");
    }
    check(section.step({.master = 0., .frame = 1. / 1.5, .end = 8., .now = 2.}) == CatchUp::Action::Wait
          && section.step({.master = 1. / 1.5, .frame = 1. / 1.5, .end = 8., .now = 2.7}) == CatchUp::Action::Play,
          "missed a slow film's restart");

    // With no known local wrap it can still seek ahead after the master restarts.
    for (const double missing : { 0.1, 0.6, 3. }) {
        Player shorter;
        shorter.catchUp.start();
        double time = 9.7 - missing;
        for (int i = 0; i < 60 * 10 && shorter.catchUp.active(); ++i)
            shorter.frame(std::fmod(time += step, 10.), false, 0.1, 10. - missing);
        check(shorter.seeks == 1 && !shorter.catchUp.active() && !shorter.paused
              && std::abs(shorter.position - std::fmod(time, 10.)) < 0.05, "did not line up with a shorter copy");
    }

    section.start();
    section.step({ .master = 61.6, .start = 60.05, .end = 61.67, .now = 15. });
    const auto seek = section.step({ .master = 60.066, .start = 60.05, .end = 61.67, .now = 15.1 });
    check(seek == CatchUp::Action::Seek && section.waiting() && std::abs(section.target() - 61.066) < 1e-6,
          "did not use a reachable first picture after a restart");

    // This one has room at first, but not for the time that the player turns out to need.
    Player slow;
    slow.catchUp.start();
    for (int i = 0; i < 60 * 30 && slow.catchUp.active(); ++i)
        slow.frame(std::fmod(i * step, 3.), false, 5., 3.);
    check(!slow.catchUp.active() && !slow.paused && slow.seeks > 0, "stays paused in a short loop");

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

void testGroupSpeedWire() {
    using namespace cplay::sync;
    Bytes data;
    writeSpeed(data, {0, 1.25, 1.25});
    writeSpeed(data, {42, 1., .97});
    unsigned int pos = 0;
    const auto normal = readSpeed(data, pos);
    check(!normal.run && normal.rate == 1.25 && normal.base == 1.25, "normal speed changed");
    const auto group = readSpeed(data, pos);
    check(group.run == 42 && group.base == 1. && group.rate == .97 && pos == data.size(),
          "group rate or playback run changed");
    auto packet = driftPacket({2, 42, 12.5, -.125});
    DriftReport sample{};
    check(parseDriftPacket(packet, sample) && sample.node == 2 && sample.run == 42
          && sample.master == 12.5 && sample.error == -.125, "wrong timing report");
    for (size_t size = 0; size < packet.size(); ++size)
        check(!parseDriftPacket(std::span(packet).first(size), sample), "reads a partial timing report");
    packet.front() = std::byte{};
    check(!parseDriftPacket(packet, sample), "another packet mistaken for a timing report");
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
        testRejoinPicture();
        testCatchUp();
        testBatch();
        testBounds();
        testVersion();
        testGroupSpeedWire();
        testSharedValue();
        sgct::SharedData::destroy();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
