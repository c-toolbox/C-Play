// SPDX-License-Identifier: GPL-3.0-or-later

#include "check.h"
#include "utils/autosave.h"
#include "utils/documentvalidation.h"
#include "utils/jsonfile.h"
#include "utils/textencoding.h"

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;
using namespace DocumentValidation;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);

    // Older playlists can omit all overrides, including the end-of-file mode.
    QJsonObject cue{{u"file"_s, u"intro.cplayfile"_s}};
    CHECK(validPlaylistEntry(cue));
    cue.insert(u"list_title"_s, u"Norrsken över sjön"_s);
    cue.insert(u"list_audio_file"_s, u"ljud/svenska.wav"_s);
    cue.insert(u"list_file_start"_s, 0);
    cue.insert(u"list_file_end"_s, 12.75);
    cue.insert(u"list_grid_mode"_s, 4);
    cue.insert(u"list_stereo_mode"_s, 3);
    for (const auto &mode : {u"pause"_s, u"continue"_s, u"loop"_s}) {
        cue.insert(u"on_file_end"_s, mode);
        CHECK(validPlaylistEntry(cue));
    }

    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto path = dir.filePath(u"Föreställning #1.cplaylist"_s);
    const QJsonDocument playlist(QJsonObject{{u"playlist"_s, QJsonArray{cue}}});
    CHECK(JsonFile::save(path, playlist));
    QFile file(path);
    CHECK(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    file.close();
    CHECK(QJsonDocument::fromJson(TextEncoding::toUtf8(bytes)) == playlist);
    CHECK(QJsonDocument::fromJson(TextEncoding::toUtf8("\xef\xbb\xbf" + bytes)) == playlist);
    // A UTF-16LE file with a BOM containing the JSON string array ["Å"].
    CHECK(TextEncoding::toUtf8(QByteArray::fromHex("fffe5b002200c50022005d00")) == u"[\"Å\"]"_s.toUtf8());

    // Same-named documents get distinct recovery files. Reopening one reuses its path.
    const auto recovery = Autosave::filePathFor(path, {}, u"cplaylist"_s);
    const auto other = dir.filePath(u"tour/Föreställning #1.cplaylist"_s);
    CHECK(!Autosave::isAutosave(path) && Autosave::isAutosave(recovery));
    CHECK(Autosave::filePathFor(other, {}, u"cplaylist"_s) != recovery);
    CHECK(Autosave::filePathFor(recovery, {}, u"cplaylist"_s) == recovery);
    CHECK(Autosave::displayName(QFileInfo(recovery)) == u"Föreställning_1");

    const auto invalidOverride = [&](const QString &key, const QJsonValue &value) {
        auto broken = cue;
        broken.insert(key, value);
        return !validPlaylistEntry(broken);
    };
    CHECK(!validPlaylistEntry(QJsonObject{}));
    CHECK(invalidOverride(u"file"_s, u" \t "_s));
    CHECK(invalidOverride(u"on_file_end"_s, u"repeat"_s));
    CHECK(invalidOverride(u"list_title"_s, 42));
    CHECK(invalidOverride(u"list_audio_file"_s, false));
    CHECK(invalidOverride(u"list_file_start"_s, -0.5));
    CHECK(invalidOverride(u"list_file_end"_s, u"12.75"_s));
    CHECK(invalidOverride(u"list_grid_mode"_s, 5));
    CHECK(invalidOverride(u"list_stereo_mode"_s, 4));
    CHECK(invalidOverride(u"list_grid_mode"_s, -1));
    CHECK(invalidOverride(u"list_stereo_mode"_s, 1.5));

    // Slides without layers are legal. One bad layer anywhere invalidates the whole show.
    const auto validShow = [](const QByteArray &json) {
        return validPresentation(QJsonDocument::fromJson(json));
    };
    CHECK(validShow(R"({"slides":[{},{"layers":[]}]})"));
    CHECK(!validShow(R"({"master":{}})"));
    CHECK(!validShow(R"({"slides":{}})"));
    CHECK(!validShow(R"({"slides":[{},null]})"));
    CHECK(!validShow(R"({"master":{"layers":{}},"slides":[]})"));
    const QJsonObject layer{{u"type"_s, u"Image"_s}, {u"title"_s, u"Intro"_s},
                            {u"path"_s, u"intro.jpg"_s}, {u"grid"_s, u"dome"_s},
                            {u"stereoscopic"_s, u"no"_s}};
    const QJsonObject slide{{u"layers"_s, QJsonArray{layer}}};
    const auto show = [&](const QJsonObject &master, const QJsonObject &last) {
        return QJsonDocument(QJsonObject{{u"master"_s, master}, {u"slides"_s, QJsonArray{slide, last}}});
    };
    CHECK(validPresentation(show(slide, slide)));
    for (const auto &field : layer.keys()) {
        auto incomplete = layer;
        incomplete.remove(field);
        const QJsonObject broken{{u"layers"_s, QJsonArray{layer, incomplete}}};
        CHECK(!validPresentation(show(broken, slide)));
        CHECK(!validPresentation(show(slide, broken)));
    }
}
