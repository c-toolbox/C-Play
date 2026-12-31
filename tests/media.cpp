// SPDX-License-Identifier: GPL-3.0-or-later

#include "check.h"
#include "utils/imagesequenceutils.h"
#include "utils/pathutils.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;
using namespace PathUtils;

int main() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto media = dir.filePath(u"Media"_s);
    const auto backup = dir.filePath(u"MediaOld"_s);
    CHECK(QDir().mkpath(media) && QDir().mkpath(backup));
    const auto touch = [](const QString &path) { return QFile(path).open(QIODevice::WriteOnly); };

    // Saving a relative path and reopening it from QML must preserve literal URL characters.
    const auto clip = u"Åre #1 (50%).mp4"_s;
    const auto path = QDir(media).filePath(clip);
    CHECK(touch(path));
    const auto url = toFileUrl(path).toString(QUrl::FullyEncoded);
    CHECK(toLocalPath(url) == path);
    CHECK(makePathRelativeTo(url, {QString(), media}) == clip);
    CHECK(checkAndCorrectPath(clip, {QString(), toFileUrl(media).toString()}) == path);
    const auto stream = u"rtsp://example.org/cam%201?channel=2"_s;
    CHECK(toLocalPath(stream) == stream);

    const auto older = QDir(backup).filePath(clip);
    CHECK(touch(older));
    CHECK(relativeTo(older, media).isEmpty());
    CHECK(makePathRelativeTo(older, {media}) == older);
    CHECK(checkAndCorrectPath(clip, {backup, media}) == older);
    CHECK(checkAndCorrectPath(clip, {media, backup}) == path);

    // Old playlists sometimes stored escaped names without the file: scheme.
    // Prefer a real literal name, and never decode a file URL twice.
    const auto spaced = QDir(media).filePath(u"part 2.mp4"_s);
    const auto escaped = QDir(media).filePath(u"part%202.mp4"_s);
    CHECK(touch(spaced));
    CHECK(checkAndCorrectPath(escaped, {}) == spaced);
    CHECK(checkAndCorrectPath(toFileUrl(escaped).toString(QUrl::FullyEncoded), {}).isEmpty());
    CHECK(checkAndCorrectPath(u"Media%2Fpart 2.mp4"_s, {dir.path()}).isEmpty());
    CHECK(touch(escaped));
    CHECK(checkAndCorrectPath(escaped, {}) == escaped);

    // Only the trailing digits identify a frame. Other takes, widths and extensions
    // must not fill a hole in the selected sequence.
    using Sequence = ImageSequenceUtils;
    for (const auto &name : {u"take2.0007.png"_s, u"take2.0009.png"_s, u"take2.0010.png"_s,
                             u"take1.0008.png"_s, u"take2.008.png"_s, u"take2.0008.jpg"_s,
                             u"take2.00x8.png"_s, u"poster.png"_s})
        CHECK(touch(dir.filePath(name)));
    const auto selected = dir.filePath(u"take2.0009.png"_s);
    const auto scan = Sequence::scanImageSequence(selected);
    CHECK(scan.ok && scan.missingFrames && scan.count == 3);
    CHECK(scan.firstIndex == 7 && scan.selectedIndex == 9 && scan.lastIndex == 10);
    CHECK(scan.prefix == u"take2." && scan.digitCount == 4 && scan.suffix == u"png");
    const auto missing = Sequence::buildFramePath(dir.path(), scan.prefix, scan.digitCount, scan.suffix, 8);
    CHECK(missing == dir.filePath(u"take2.0008.png"_s));
    CHECK(!Sequence::scanImageSequence(missing).ok);
    CHECK(touch(missing));
    const auto complete = Sequence::scanImageSequence(selected);
    CHECK(complete.ok && !complete.missingFrames && complete.count == 4);
    CHECK(!Sequence::scanImageSequence(dir.filePath(u"poster.png"_s)).ok);
    CHECK(Sequence::expectedFrameCount(7, 10, 2) == 2);
    CHECK(Sequence::expectedFrameCount(10, 7, 2) == 2);
    CHECK(Sequence::expectedFrameCount(7, 10, 0) == 4);
}
