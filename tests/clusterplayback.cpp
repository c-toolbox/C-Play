// SPDX-License-Identifier: GPL-3.0-or-later
#include <sgct/opengl.h>
#include "clusterplayback.h"

#include "application.h"
#include "layers/baselayer.h"
#include "layersmodel.h"
#include "mpvobject.h"
#include "playercontroller.h"
#include "playlist/playlistitem.h"
#include "playlist/playlistmodel.h"
#include "slidesmodel.h"
#include "telemetry/nodeloaderverifier.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QWindow>
#include <algorithm>
#include <atomic>
#include <utility>

// Only compiled into opt-in builds. The launcher gives each process a private
// working directory and reads its trace after normal cluster shutdown.
namespace PlaybackTest {
using namespace Qt::StringLiterals;
static QByteArray scenario;
bool active = false;

void initialize() {
    scenario = qgetenv("CPLAY_PLAYBACK_TEST");
    active = !scenario.isEmpty();
    if (active)
        QStandardPaths::setTestModeEnabled(true);
}

// QElapsedTimer's reference clock is shared by processes on the same host.
static qint64 nowMs() {
    QElapsedTimer clock;
    clock.start();
    return clock.msecsSinceReference();
}

void recordSeek() {
    if (scenario != "continuous-sync")
        return;
    QFile events(u"seeks.csv"_s);
    if (!events.open(QIODevice::Append))
        qFatal("Cannot write mpv seek event");
    events.write(QByteArray::number(nowMs()) + '\n');
}

void recordSpeed(double position, double rate) {
    if (scenario != "continuous-sync")
        return;
    QFile events(u"speeds.csv"_s);
    if (!events.open(QIODevice::Append))
        qFatal("Cannot write mpv speed command");
    events.write(QByteArray::number(position, 'g', 17) + ',' + QByteArray::number(rate, 'g', 17) + '\n');
}

// Each clip has a white reference bar and nine frame number bits in its
// own half of the scanline. At a dissolve the brighter half is readable
// and the relative brightness gives the contribution of the second clip.
struct Picture {
    int number = -1;
    int mix = 0;
};

static Picture readPicture(unsigned int texture, bool readMarkerOnly = false) {
    if (!texture)
        return {};
    unsigned char row[320]{};
    if (readMarkerOnly) {
        // On some drivers a texture readback stages the full 8K surface.
        // Read a single scanline through a framebuffer instead.
        GLint previous;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
        GLuint fbo;
        glCreateFramebuffers(1, &fbo);
        glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, texture, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glReadPixels(0, 90, 320, 1, GL_RED, GL_UNSIGNED_BYTE, row);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, previous);
        glDeleteFramebuffers(1, &fbo);
    } else {
        glGetTextureSubImage(texture, 0, 0, 90, 0, 320, 1, 1, GL_RED, GL_UNSIGNED_BYTE, sizeof(row), row);
    }
    auto bar = [&row](int n) { return row[n * 16 + 8]; };
    const int total = bar(0) + bar(10);
    if (total < 200)
        return {};
    const int offset = bar(0) > bar(10) ? 0 : 10;
    int number = 0;
    for (int bit = 0; bit < 9; ++bit)
        number |= int(bar(offset + bit + 1) > bar(offset) / 2) << bit;
    return {number, qRound(100. * bar(10) / total)};
}

// takeVideo swaps the two FBOs before it schedules a redraw. Only sample
// the master after its renderer has actually composited the two pictures.
static std::atomic<Picture> picture{Picture{}};

void sampleMaster(unsigned int texture) {
    picture = readPicture(texture);
}

static void sample(Picture frame, bool paused, const char *phase, int visibility, int foreground) {
    const auto now = nowMs();
    static QFile trace(u"frames.csv"_s);
    if (!trace.isOpen() && !trace.open(QIODevice::WriteOnly))
        qFatal("Cannot open playback trace");
    trace.write(QByteArray::number(now) + ',' + phase + ',' + QByteArray::number(frame.number)
                + ',' + QByteArray::number(paused) + ',' + QByteArray::number(frame.mix)
                + ',' + QByteArray::number(visibility) + ',' + QByteArray::number(foreground) + '\n');
    trace.flush(); // The launcher follows the master's trace to restart a node.
}

void sampleNode(BaseLayer &mainVideo, BaseLayer *outgoing, BaseLayer *foreground,
                const std::vector<std::shared_ptr<BaseLayer>> &slides,
                const std::vector<std::shared_ptr<BaseLayer>> &shown) {
    static qint64 last = -1;
    const auto now = nowMs();
    if (last >= 0 && now - last < 15)
        return;
    last = now;
    // Only one scenario has a video in a slide.
    const bool inSlide = !slides.empty() && slides.front() && slides.front()->ready();
    BaseLayer &layer = inSlide ? *slides.front() : mainVideo;
    // Scenarios can put each node off by its own time, once.
    static int offset = qEnvironmentVariableIntValue("CPLAY_PLAYBACK_OFFSET_MS");
    if (offset && layer.position() > 2.)
        layer.setTimePosition(layer.position() + std::exchange(offset, 0) / 1000., true);
    // updateFrame() can make a texture ready after the draw list was built.
    // Count it only on a frame that actually included the layer.
    const auto visible = [&shown](BaseLayer *candidate) {
        return candidate && std::any_of(shown.begin(), shown.end(),
            [candidate](const auto &item) { return item.get() == candidate; });
    };
    const bool submitted = visible(&layer);
    Picture frame = submitted && layer.ready() ? readPicture(layer.textureId(), scenario == "continuous-sync") : Picture{};
    // Nodes composite two separate textures. Verify both inputs during
    // the dissolve and record the incoming layer's actual opacity.
    if (scenario == "transition" && frame.mix > 95 && layer.alpha() < 1.f) {
        const auto old = visible(outgoing) && outgoing->ready() ? readPicture(outgoing->textureId()) : Picture{};
        if (old.number < 0 || old.mix > 5 || outgoing->alpha() < .99f)
            frame.number = -1;
        frame.mix = qRound(100 * layer.alpha());
    }
    const int fg = visible(foreground) && foreground->ready() && foreground->textureId()
        ? qRound(100 * foreground->alpha()) : 0;
    sample(frame, layer.pause(), "node", submitted ? qRound(100 * layer.alpha()) : 0, fg);
}

static QString media(const QString &name) {
    return QDir::cleanPath(QDir::current().absoluteFilePath(u"../"_s + name));
}

class Driver : public QObject {
public:
    explicit Driver(MpvObject *player) : QObject(player), player(player) {
        for (QWindow *window : QGuiApplication::topLevelWindows())
            window->setPosition(-4000, -4000);
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer, &QTimer::timeout, this, &Driver::tick);
        timer.start(25);
    }

private:
    MpvObject *player;
    QTimer timer;
    const char *phase = "loading";
    qint64 next = 0;
    int step = 0;
    int lastLoad = 0;
    int prepared = 0;
    // These let a short clip loop, and do nothing else.
    const bool loops = scenario == "loop-sync" || scenario == "loop-sound" || scenario.startsWith("loop-ahead")
        || scenario == "frame-offset";
    BaseLayer *slideVideo = nullptr; // Sampled instead of the main video.

    void advance(const char *name, int milliseconds) {
        phase = name;
        next = nowMs() + milliseconds;
        ++step;
    }

    void finish() {
        timer.stop();
        if (scenario == "transition")
            player->clearPlaylist(); // Discard the temporary cue before the unsaved-changes check.
        if (slideVideo)
            Application::instance().slidesModel()->setSlidesNeedsSave(false);
        Application::instance().quitApp();
    }

    bool loaded(const QString &report) {
        const auto state = NodeLoaderVerifier::instance().mainVideoLoadState();
        const int id = state.value(u"id"_s).toInt();
        if (id <= lastLoad || !state.value(u"ready"_s).toBool() || picture.load().number < 0)
            return false;
        if (state.value(u"timingWarnings"_s).toArray() != QJsonArray::fromStringList(player->nodesTimingWarnings()))
            qFatal("Load notice timing warnings differ from the main video load state");
        lastLoad = id;
        QFile file(report);
        if (!file.open(QIODevice::WriteOnly))
            qFatal("Cannot write node load result");
        file.write(QJsonDocument(state).toJson());
        return true;
    }

    void tick() {
        // The master does not draw the slide's video. Its position says which picture is due.
        const Picture shown = slideVideo ? Picture{qRound(30 * slideVideo->position())} : picture.load();
        sample(shown, slideVideo ? slideVideo->pause() : player->pause(), phase, player->visibility(),
               qRound(100 * Application::instance().player()->foregroundVisibility()));
        if (nowMs() < next)
            return;
        if (step == 0) {
            if (loaded(u"load.json"_s)) {
                player->setVisibility(100);
                if (scenario.startsWith("slide-"))
                    addToSlides();
                advance("ready", slideVideo ? 1500 : 500);
            }
        } else if (scenario == "section-loop") {
            section();
        } else if (step == 1) {
            if (loops || scenario == "loop-check" || scenario == "rejoin-loop" || scenario.startsWith("rejoin-shorter"))
                player->setEofMode(2);
            // Exercise the real startup settings for shared playback. Override
            // only the cases that specifically test other correction modes.
            if (scenario == "continuous-sync") {
                SyncHelper::instance().update([](const auto &v) {
                    if (!v.frameSyncEnabled || v.frameSyncSeekThreshold != 0. || v.frameSyncInitialOffset != 0.
                        || v.frameSyncSpeedAdjustThreshold != .025 || v.frameSyncMaxSpeedAdjust != .03)
                        qFatal("Expected the default 8K frame sync preset");
                });
            } else if (scenario == "frame-sync" || scenario == "frame-offset") {
                SyncHelper::instance().updateMpv([](auto &v) {
                    v.frameSyncEnabled = v.frameSyncDirty = true;
                    v.frameSyncSeekThreshold = 5.;
                    v.frameSyncSpeedAdjustThreshold = .02;
                    v.frameSyncMaxSpeedAdjust = .5;
                    v.frameSyncInitialOffset = scenario == "frame-offset" ? .2 : .015;
                });
            } else if (scenario == "loop-check" || scenario == "slide-section") {
                SyncHelper::instance().updateMpv([](auto &v) {
                    v.frameSyncEnabled = false;
                    v.frameSyncDirty = true;
                });
            }
            if (slideVideo)
                player->setVisibility(0); // Shows and starts the video behind it.
            else
                player->setPause(false);
            advance("play", loops ? 13200 : 1600);
        } else if (scenario == "continuous-sync") {
            // Move the target in both directions without flushing either decoder.
            if (step == 2 || step == 3) {
                SyncHelper::instance().updateMpv([this](auto &v) {
                    v.frameSyncInitialOffset = step == 2 ? .1 : 0.;
                    v.frameSyncDirty = true;
                });
                advance(step == 2 ? "lead" : "aligned", 6000);
            } else if (step == 4) {
                player->setPause(true);
                advance("finish", 1200);
            } else {
                finish();
            }
        } else if (loops) {
            if (step == 2) {
                player->setPause(true);
                advance("finish", 500);
            } else {
                finish();
            }
        } else if (scenario == "frame-sync" || scenario == "loop-check" || scenario == "slide-section")
            follow();
        else if (scenario == "slide-pause")
            pauseSlide();
        else if (scenario.startsWith("rejoin"))
            rejoin();
        else if (scenario == "load-failure" || scenario == "timing-mismatch")
            failure();
        else if (scenario == "transition")
            transition();
        else if (scenario == "rapid")
            rapid();
        else
            playback();
    }

    void playback() {
        switch (step) {
        case 2: player->setPause(true); advance("pause", 1000); break;
        case 3: player->setPosition(4.25); advance("seek", 1000); break;
        case 4: player->seek(-2); advance("back", 1000); break;
        case 5:
            player->setEofMode(2);
            player->setPause(false);
            advance("loop", 5200);
            break;
        case 6: player->setPause(true); advance("finish", 800); break;
        default: finish();
        }
    }

    // A section that repeats does so with every end mode of the file.
    void section() {
        switch (step) {
        case 1:
            player->setLoadedAsCurrentEditItem();
            // From just after a picture, which mpv shows nevertheless.
            player->playSectionsModel()->currentEditItem()->addSection(u"Loop"_s, 2.003, 4., 4);
            player->setPause(false);
            repeatSection(0, "end-pause");
            break;
        case 2: repeatSection(1, "end-continue"); break;
        case 3: repeatSection(2, "end-loop"); break;
        case 4: player->setPause(true); advance("finish", 500); break;
        default: finish();
        }
    }

    void repeatSection(int eofMode, const char *name) {
        player->setEofMode(eofMode);
        player->loadSection(0);
        advance(name, 4700);
    }

    // A video that repeats, also with a section of its own. The main video has none.
    void addToSlides() {
        auto *slide = Application::instance().slidesModel()->masterSlide();
        slideVideo = slide->layer(slide->addLayerBasedOnMime(QUrl::fromLocalFile(media(u"test.mp4"_s))));
        if (!slideVideo)
            qFatal("Cannot add a video to the slide");
        slideVideo->setShouldPreLoad(true);
        slideVideo->setEOFMode(2);
        if (scenario == "slide-section")
            slideVideo->setLoopTime(1., 5., true);
    }

    // sampleNode() puts the nodes off at 2 s, which is seen in "apart". They come back in "follow".
    void follow() {
        switch (step) {
        case 2: advance("apart", 1200); break;
        case 3:
            // From now on nodes check for drift all the time, not only around the restart.
            if (scenario == "loop-check")
                SyncHelper::instance().updateMpv([](auto &v) { v.timeThresholdOnLoopCheckTime = 10.; });
            advance("follow", scenario == "frame-sync" ? 3800 : 2200);
            break;
        case 4: advance("together", 1600); break;
        case 5: player->setPause(true); advance("finish", 800); break;
        default: finish();
        }
    }

    // The nodes are put off at 2 s as well, and so are paused on other pictures than the master.
    void pauseSlide() {
        switch (step) {
        case 2: advance("apart", 1200); break;
        case 3: slideVideo->setPause(true); advance("pause", 1500); break;
        case 4: slideVideo->setPause(false); advance("together", 1600); break;
        case 5: slideVideo->setPause(true); advance("finish", 1500); break;
        default: finish();
        }
    }

    void rejoin() {
        switch (step) {
        case 2: advance("disconnect", 700); break;
        case 3:
            player->setVisibility(65);
            Application::instance().player()->setForegroundImageFile(media(u"foreground.png"_s));
            Application::instance().player()->setForegroundVisibility(.4f);
            advance("offline", 800);
            break;
        case 4: advance("restart", 5000); break;
        case 5: advance("rejoined", scenario == "rejoin-loop" ? 4000 : 1600); break;
        case 6: player->setPause(true); advance("finish", 900); break;
        case 7:
            if (scenario == "rejoin") {
                player->setPause(false);
                advance("resync", 1600);
            } else {
                finish();
            }
            break;
        default: finish();
        }
    }

    void failure() {
        switch (step) {
        case 2:
            player->loadFile(media(u"other.mp4"_s), false);
            advance("replace", 0);
            break;
        case 3:
            if (loaded(u"retry.json"_s)) {
                player->setPause(false);
                advance("recovered", 1700);
            }
            break;
        default: finish();
        }
    }

    void transition() {
        switch (step) {
        case 2: {
            const int index = player->addFileToPlaylist(media(u"other.mp4"_s));
            prepared = player->prepareVideo(index);
            if (!prepared)
                qFatal("Cannot prepare second clip");
            advance("prepare", 1300);
            break;
        }
        case 3: {
            const auto state = player->standby().value(u"state"_s).toString();
            if (state == u"failed"_s)
                qFatal("Second clip failed to load on standby");
            if (state == u"ready"_s) {
                if (!player->takeVideo(prepared, 1))
                    qFatal("Cannot take prepared video");
                advance("dissolve", 0);
            }
            break;
        }
        case 4:
            if (player->standby().value(u"state"_s).toString() == u"idle"_s)
                advance("taken", 1600);
            break;
        default: finish();
        }
    }

    void rapid() {
        if (step < 14) {
            player->setPause(step % 2 == 0);
            player->setPosition(step % 2 == 0 ? 4.5 : .75);
            advance("burst", 40);
            return;
        }
        switch (step) {
        case 14: player->loadFile(media(u"other.mp4"_s), false); advance("swap", 60); break;
        case 15: player->loadFile(media(u"test.mp4"_s), false); advance("swap", 60); break;
        case 16: player->loadFile(media(u"other.mp4"_s), false); advance("swap", 100); break;
        case 17:
            if (loaded(u"retry.json"_s)) {
                player->setPause(true);
                player->setPosition(1.);
                player->setPosition(4.);
                player->setPosition(2.5);
                advance("settled", 1200);
            }
            break;
        case 18: player->setPause(false); advance("resume", 1600); break;
        default: finish();
        }
    }
};

void startMaster() {
    auto *player = Application::instance().player()->mpv();
    if (!player)
        qFatal("The C-Play UI did not create its player");
    new Driver(player); // Owned by the player.
}
} // namespace PlaybackTest
