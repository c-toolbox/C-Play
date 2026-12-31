// SPDX-License-Identifier: GPL-3.0-or-later

#include "check.h"
#include "utils/multivideoconfig.h"
#include "utils/nodemediafolder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto put = [&](const QString &relative) {
        QFile file(dir.filePath(relative));
        return QDir().mkpath(QFileInfo(file).path()) && file.open(QIODevice::WriteOnly);
    };
    const auto master = dir.filePath(u"Show.mp4"_s);
    CHECK(put(u"Show.mp4"_s));
    std::string fallback, map;
    NodeMediaFolder::filesForNodes(master, fallback, map);
    CHECK(fallback == master.toStdString() && map.empty());

    // Scan the master's disk, then use only the transmitted map to choose node files.
    CHECK(put(u"Show_NODE.mp4"_s));
    CHECK(put(u"Show_NODES/Dome/Show.mov"_s));
    CHECK(put(u"Show_NODES/Dome/Swedish.WAV"_s));
    CHECK(put(u"Show_NODES/Dome/English.flac"_s));
    CHECK(put(u"Show_NODES/Sound/Other.mp4"_s));
    CHECK(put(u"Show_NODES/Sound/Mix.wav"_s));
    CHECK(put(u"Show_NODES/Empty/Show.json"_s));
    NodeMediaFolder::filesForNodes(master, fallback, map);
    CHECK(fallback == dir.filePath(u"Show_NODE.mp4"_s).toStdString());
    const auto dome = NodeMediaFolder::entryForNode(map, "dome");
    CHECK(dome && dome->video == dir.filePath(u"Show_NODES/Dome/Show.mov"_s).toStdString());
    CHECK(dome->audio.size() == 2);
    CHECK(dome->audio[0] == dir.filePath(u"Show_NODES/Dome/English.flac"_s).toStdString());
    CHECK(dome->audio[1] == dir.filePath(u"Show_NODES/Dome/Swedish.WAV"_s).toStdString());
    const auto sound = NodeMediaFolder::entryForNode(map, "Sound");
    CHECK(sound && sound->audioOnly() && sound->audio.size() == 1 && sound->audio[0].ends_with("/Mix.wav"));
    CHECK(!NodeMediaFolder::entryForNode(map, "Empty"));
    CHECK(!NodeMediaFolder::entryForNode(map, "Unknown"));

    CHECK(put(u"Show_NODES/default/Show.mp4"_s));
    map = NodeMediaFolder::buildMapJson(master);
    const auto other = NodeMediaFolder::entryForNode(map, "Unknown");
    CHECK(other && other->video.ends_with("/default/Show.mp4") && other->audio.empty());
    const auto specific = NodeMediaFolder::entryForNode(map, "SOUND");
    CHECK(specific && specific->audioOnly());
    CHECK(!NodeMediaFolder::entryForNode("{", "Dome"));

    // A composition can override the file and audio separately for each node.
    MultiVideoConfig composition;
    CHECK(!composition.loadFromString(R"({"videos":[]})"));
    CHECK(!composition.loadFromString(R"({"videos":{}})"));
    CHECK(composition.loadFromString(R"({
        "master":{"file":"preview.mp4","gridMode":"Dome","stereoMode":"SBS_3D"},
        "videos":[
            {"eyeMode":"left","pathTemplate":"{nodeId}/left.mp4","audio":true,"audioFile":"mix.wav",
             "paths":{"Dome":{"file":"custom.mp4","audio":false},"Side":{"audioFile":"side.wav"}}},
            {"type":"audio","paths":{"Sound":"soundtrack.wav"}}
        ]})"));
    CHECK(composition.masterFile() == "preview.mp4");
    CHECK(composition.masterParams().gridMode == 2 && composition.masterParams().stereoMode == 1);
    CHECK(composition.entries().size() == 2);
    const auto &left = composition.entries()[0];
    CHECK(left.eyeMode == 1 && MultiVideoConfig::resolvePathForNode(left, "Dome") == "custom.mp4");
    CHECK(!MultiVideoConfig::audioEnabledForNode(left, "Dome"));
    CHECK(MultiVideoConfig::resolvePathForNode(left, "Side") == "Side/left.mp4");
    CHECK(MultiVideoConfig::audioEnabledForNode(left, "Side"));
    CHECK(MultiVideoConfig::audioFileForNode(left, "Side") == "side.wav");
    CHECK(MultiVideoConfig::audioFileForNode(left, "Rear") == "mix.wav");
    const auto &track = composition.entries()[1];
    CHECK(track.audioOnly && MultiVideoConfig::audioEnabledForNode(track, "Sound"));
    CHECK(MultiVideoConfig::resolvePathForNode(track, "Sound") == "soundtrack.wav");
    CHECK(MultiVideoConfig::resolvePathForNode(track, "Dome").empty());
}
