/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "streamsettings.h"
#include "mpvlayer.h"
#include "utils/syncframe.h"
#include "audio/jackaudioinput.h"
#include "nodeaudio/layeraudiorelay.h"
#include "application.h"
#include "audiosettings.h"
#include "track.h"
#include "qthelper.h"
#include "utils/framesynccontroller.h"
#include "utils/streampageresolver.h"
#include "utils/ytdlpresolver.h"
#include <utility>
#include <sgct/sgct.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace {
// Grace window between issuing loadfile and declaring the load failed when mpv is still idle.
constexpr std::chrono::seconds kMpvLoadFailureGrace{3};

// Points mpv's JACK output (ao=jack) at the layer's JackAudioInput, or back at the system
// playback ports (mpv's defaults). Read when the audio output opens: ao-reload applies it.
void applyJackOptions(MpvLayer::mpvData& vd) {
    mpv::qt::set_property(vd.handle, QStringLiteral("jack-name"), QString::fromStdString(vd.jackMpvName), vd.loggingOn);
    if (vd.jackAudio) {
        mpv::qt::set_property(vd.handle, QStringLiteral("jack-port"),
                              QStringLiteral("^%1:in_").arg(QString::fromStdString(vd.jackClientName)), vd.loggingOn);
        mpv::qt::set_property(vd.handle, QStringLiteral("jack-connect"), true, vd.loggingOn);
    } else {
        mpv::qt::set_property(vd.handle, QStringLiteral("jack-port"), QString(), vd.loggingOn);
    }
}

// Lowest free number per layer type, so a re-created layer gets its old JACK name back
// (keeps patchbay connections stable). JACK itself appends -01, -02 on clashes between
// processes (master and nodes sharing one server).
std::mutex jackNumbersMutex;
std::map<std::string, std::set<int>> jackNumbersInUse;

int acquireJackNumber(const std::string& type) {
    const std::lock_guard<std::mutex> lock(jackNumbersMutex);
    auto& used = jackNumbersInUse[type];
    int n = 1;
    while (used.contains(n))
        ++n;
    used.insert(n);
    return n;
}

bool hasLoadedFile(MpvLayer::mpvData& vd) {
    const std::lock_guard<std::mutex> lock(vd.loadStatusMutex);
    return !vd.loadedFile.empty();
}

void reloadAudioOutput(MpvLayer::mpvData& vd) {
    if (vd.mpvInitialized && vd.handle && hasLoadedFile(vd))
        mpv::qt::command_async(vd.handle, QStringList() << QStringLiteral("ao-reload"));
}

void applyAudioOutput(MpvLayer::mpvData& vd) {
    if (vd.relayingAudio()) {
        // The PCM pipe is the only mpv output. Volume and mute apply at transmission.
        mpv::qt::set_property(vd.handle, QStringLiteral("mute"), false, vd.loggingOn);
        mpv::qt::set_property(vd.handle, QStringLiteral("volume"), 100, vd.loggingOn);
        return;
    }
    if (AudioSettings::useCustomAudioOutput()) {
        if (AudioSettings::useAudioDevice()) {
            mpv::qt::set_property(vd.handle, QStringLiteral("audio-device"), AudioSettings::preferredAudioOutputDevice(), vd.loggingOn);
        }
        else if (AudioSettings::useAudioDriver()) {
            mpv::qt::set_property(vd.handle, QStringLiteral("ao"), AudioSettings::preferredAudioOutputDriver(), vd.loggingOn);
        }
    }
    // setVolumeMute only stores the mute while a node's audio is off: apply it once audio is on.
    if (vd.audioEnabled) {
        const bool mute = vd.volumeMute || (vd.isMaster && !AudioSettings::enableAudioOnMaster());
        mpv::qt::set_property(vd.handle, QStringLiteral("mute"), mute, vd.loggingOn);
    }
}
} // namespace

void loadTracks(MpvLayer::mpvData& vd) {
    if (vd.handle && vd.mpvInitialized && hasLoadedFile(vd)) {
        std::vector<Track> audioTracks;
        const QList<QVariant> tracks = mpv::qt::get_property(vd.handle, QStringLiteral("track-list")).toList();
        int audioIndex = 0;
        bool hasVideo = false;
        for (const auto& track : tracks) {
            const auto t = track.toMap();
            // With vid=no a video track is never rendered, so the file counts as audio only.
            if (t[QStringLiteral("type")] == QStringLiteral("video") && !t[QStringLiteral("albumart")].toBool()
                && !vd.videoDisabled)
                hasVideo = true;
            if (track.toMap()[QStringLiteral("type")] == QStringLiteral("audio")) {
                auto newTrack = Track();
                newTrack.setCodec(t[QStringLiteral("codec")].toString().toStdString());
                newTrack.setType(t[QStringLiteral("type")].toString().toStdString());
                newTrack.setDefaut(t[QStringLiteral("default")].toBool());
                newTrack.setDependent(t[QStringLiteral("dependent")].toBool());
                newTrack.setForced(t[QStringLiteral("forced")].toBool());
                newTrack.setId(t[QStringLiteral("id")].toLongLong());
                newTrack.setSrcId(t[QStringLiteral("src-id")].toLongLong());
                newTrack.setFfIndex(t[QStringLiteral("ff-index")].toLongLong());
                newTrack.setLang(t[QStringLiteral("lang")].toString().toStdString());
                newTrack.setTitle(t[QStringLiteral("title")].toString().toStdString());
                newTrack.setIndex(audioIndex);

                audioTracks.push_back(newTrack);
                audioIndex++;
            }
        }
        vd.hasVideo = hasVideo;
        const std::lock_guard<std::mutex> lock(vd.tracksMutex);
        vd.audioTracks = std::move(audioTracks);
    }
}

// Node media folders: the id of the audio track that comes from the file named fileName (no
// folder, case-insensitive). A track of the opened file itself comes from loadedFile. -1 if none.
int audioTrackIdForFile(MpvLayer::mpvData& vd, const QString& fileName) {
    if (fileName.isEmpty())
        return -1;
    QString mainFile;
    {
        const std::lock_guard<std::mutex> lock(vd.loadStatusMutex);
        mainFile = QString::fromStdString(vd.loadedFile);
    }
    const QList<QVariant> tracks = mpv::qt::get_property(vd.handle, QStringLiteral("track-list")).toList();
    for (const auto& track : tracks) {
        const auto t = track.toMap();
        if (t[QStringLiteral("type")] != QStringLiteral("audio"))
            continue;
        const QString source = t[QStringLiteral("external")].toBool()
            ? t[QStringLiteral("external-filename")].toString() : mainFile;
        if (QFileInfo(source).fileName().compare(fileName, Qt::CaseInsensitive) == 0)
            return t[QStringLiteral("id")].toInt();
    }
    return -1;
}

void loadAudioId(MpvLayer::mpvData& vd) {
    if (vd.handle && vd.mpvInitialized) {
        bool byFile = false;
        QString wanted;
        QString fallback;
        {
            const std::lock_guard<std::mutex> lock(vd.audioSelectMutex);
            byFile = vd.selectAudioByFile;
            wanted = QString::fromStdString(vd.audioTrackFile);
            if (!vd.audioFiles.empty())
                fallback = QFileInfo(QString::fromStdString(vd.audioFiles.front())).fileName();
        }
        if (byFile) {
            // The master's track when this node has a file with the same name, else the first
            // of the node's audio files (never the video's own audio).
            int id = audioTrackIdForFile(vd, wanted);
            if (id < 0)
                id = audioTrackIdForFile(vd, fallback);
            if (id >= 0)
                mpv::qt::set_property(vd.handle, QStringLiteral("aid"), id, vd.loggingOn);
            else
                mpv::qt::set_property(vd.handle, QStringLiteral("aid"), QStringLiteral("auto"), vd.loggingOn);
            return;
        }
        // A YouTube URL can resolve to a different set of tracks on each load or node.
        // Keep the requested id for later track-list changes, but play the default if
        // that track is missing. Release the lock before calling back into mpv.
        const int requested = vd.audioId;
        bool useDefault = requested <= 0;
        if (vd.isYoutube && !useDefault) {
            const std::lock_guard<std::mutex> lock(vd.tracksMutex);
            useDefault = std::none_of(vd.audioTracks.begin(), vd.audioTracks.end(),
                [requested](const Track& track) { return track.id() == requested; });
        }
        if (useDefault) {
            mpv::qt::set_property(vd.handle, QStringLiteral("aid"), QStringLiteral("auto"), vd.loggingOn);
        }
        else {
            mpv::qt::set_property(vd.handle, QStringLiteral("aid"), requested, vd.loggingOn);
        }
    }
}

// Load the global mpv configuration files (all + master-only or nodes-only). A node can
// switch configuration folder at runtime, so read the paths through a locked snapshot.
static void loadGlobalConfigurations(mpv_handle* handle, bool isMaster, bool loggingOn) {
    const auto conf = SyncHelper::instance().configurationSnapshot();
    mpv::qt::load_configurations(handle, QString::fromStdString(conf.confAll), loggingOn);
    mpv::qt::load_configurations(handle, QString::fromStdString(isMaster ? conf.confMasterOnly : conf.confNodesOnly), loggingOn);
}

// Resolve the root folder containing the per-layer mpv options files.
// Mirrors the logic used by MpvOptionsModel so the UI and the loader agree.
static std::string mpvConfRootFolder() {
    const QString confAll = QString::fromStdString(SyncHelper::instance().configurationSnapshot().confAll);
    if (!confAll.isEmpty()) {
        QDir dir = QFileInfo(confAll).absoluteDir();
        if (dir.cdUp() && dir.exists())
            return dir.absolutePath().toStdString();
    }

    const QString nextToApp = QCoreApplication::applicationDirPath() + QStringLiteral("/data/mpv-conf");
    if (QDir(nextToApp).exists())
        return nextToApp.toStdString();

    return "./data/mpv-conf";
}

// Build the per-layer mpv options file path based on the layer type suffix.
// Returns an empty string if no options should be applied, or if the file
// does not exist (a missing options file is not an error, we simply keep the
// global configuration).
std::string mpvOptionsFilePath(const MpvLayer::mpvData& vd) {
    if (vd.mpvOptionsName.empty())
        return "";

    std::string suffix;
    switch (static_cast<BaseLayer::LayerType>(vd.layerType)) {
    case BaseLayer::VIDEO:
        suffix = "_video";
        break;
    case BaseLayer::AUDIO:
        suffix = "_audio";
        break;
    case BaseLayer::STREAM:
        suffix = "_stream";
        break;
#ifdef YOUTUBE_LAYER
    case BaseLayer::YOUTUBE:
        suffix = "_youtube";
        break;
#endif
    default:
        return "";
    }

    const std::string path = mpvConfRootFolder() + "/" + vd.mpvOptionsName.get() + suffix + ".json";
    if (!QFileInfo::exists(QString::fromStdString(path))) {
        sgct::Log::Warning(std::format("Could not find mpv options file: {}. Using global settings only.", path));
        return "";
    }

    return path;
}

// on_load hook of stream layers: a web player page (".../index.html") is swapped for the
// HLS/DASH address it plays, so mpv opens the stream instead of failing on the HTML. Runs
// on the mpv event thread while mpv waits for the hook; every machine resolves it itself.
static void resolveStreamPage(MpvLayer::mpvData& vd) {
    vd.streamPageError.clear();
    char* openName = mpv_get_property_string(vd.handle, "stream-open-filename");
    if (!openName)
        return;
    const std::string url = openName;
    mpv_free(openName);
    if (!StreamPageResolver::mayBeWebPage(url))
        return;

    std::string error;
    const std::string streamUrl = StreamPageResolver::findStreamUrl(url, error, &vd.terminate);
    if (!streamUrl.empty()) {
        sgct::Log::Info(std::format("Stream page '{}' plays '{}': opening that.", url, streamUrl));
        mpv_set_property_string(vd.handle, "stream-open-filename", streamUrl.c_str());
    } else if (!error.empty()) {
        vd.streamPageError = error;
        sgct::Log::Warning(std::format("Stream page '{}': {}.", url, error));
    }
}

// Reads the stereoscopic 3D tag of the file and fits its frames. False while mpv has no video.
static bool updateStereoTag(MpvLayer::mpvData &vd, bool &packed) {
    const auto tag = StereoTag::read(vd.handle);
    if (!tag)
        return false;
    vd.frameFit.apply(vd.handle, *tag);
    vd.taggedStereoMode = tag->stereoMode;
    vd.taggedRightEyeFirst = tag->rightEyeFirst;
    packed = tag->packed;
    return true;
}

void on_mpv_events(MpvLayer::mpvData &vd, BaseLayer::RenderParams) {
    while (vd.handle) {
        const bool generalLoggingEnabled = SyncHelper::instance().variables.generalLoggingEnabled.load();
        if (generalLoggingEnabled != vd.generalLoggingApplied) {
            mpv_request_log_messages(vd.handle, generalLoggingEnabled ? "debug"
                : (vd.loggingOn && !vd.logLevel.empty() ? vd.logLevel.c_str() : "error"));
            vd.generalLoggingApplied = generalLoggingEnabled;
        }
        mpv_event *event = mpv_wait_event(vd.handle, 0.1);
        if (event->event_id == MPV_EVENT_NONE) {
            break;
        }
        switch (event->event_id) {
        case MPV_EVENT_IDLE:
            vd.playerIdle = true;
            break;
        case MPV_EVENT_SEEK:
        case MPV_EVENT_START_FILE:
            vd.playerIdle = false;
            vd.playerSeeking = true;
            if (vd.relayingAudio())
                vd.audioRelay->reset();
            break;
        case MPV_EVENT_FILE_LOADED: {
            // The file is open and playing - any pending load failure no longer applies.
            {
                const std::lock_guard<std::mutex> lock(vd.loadStatusMutex);
                vd.fileLoaded = true;
                vd.pendingLoadError.clear();
            }
            vd.loadFailed = false;
            // Always read the track list so hasAudio() is accurate even when audio
            // is disabled; only apply the selection/volume when audio is enabled.
            loadTracks(vd);
            if (vd.audioEnabled) {
                loadAudioId(vd);
                mpv::qt::set_property(vd.handle, QStringLiteral("volume"), vd.relayingAudio() ? 100 : vd.volume, vd.loggingOn);
            }
            if (vd.isStream && !vd.isYoutube) {
                // A stream path with a known duration is a finished recording (an HLS
                // playlist with #EXT-X-ENDLIST, an MP4 over HTTP), not a live feed: untimed
                // would play it at decoding speed until it holds the last frame. A live
                // source (live HLS, RTSP, SRT, UDP) reports no duration and stays untimed.
                double duration = 0.0;
                const bool finite = mpv_get_property(vd.handle, "duration", MPV_FORMAT_DOUBLE, &duration) >= 0
                    && duration > 0.0;
                if (finite)
                    sgct::Log::Info(std::format("Stream has a duration ({:.1f} s): playing it at normal speed, not untimed.", duration));
                mpv::qt::set_property(vd.handle, QStringLiteral("untimed"), !finite, vd.loggingOn);
            }
            if (vd.fileLoadedCallback) {
                vd.fileLoadedCallback(mpv::qt::get_property(vd.handle, QStringLiteral("video-codec")).toString().toStdString());
            }
            break;
        }
        case MPV_EVENT_VIDEO_RECONFIG: {
            // Before updateRendering below: the first frame drawn must be fitted already.
            bool packed = false;
            updateStereoTag(vd, packed);
            // Retrieve the new video size. The display size of a packed frame says nothing.
            int64_t w, h;
            if (mpv_get_property(vd.handle, packed ? "width" : "dwidth", MPV_FORMAT_INT64, &w) >= 0 &&
                mpv_get_property(vd.handle, packed ? "height" : "dheight", MPV_FORMAT_INT64, &h) >= 0 &&
                w > 0 && h > 0) {
                vd.pendingWidth = static_cast<int>(w);
                vd.pendingHeight = static_cast<int>(h);
                vd.reconfigs++;
                const double held = vd.heldPosition;
                mpv::qt::set_property_async(vd.handle, QStringLiteral("time-pos"), held >= 0. ? held : vd.timePos);
                // Last: the layer is ready with this, and a node that catches up seeks at once.
                vd.updateRendering = (vd.reconfigs > vd.reconfigsBeforeUpdate);
            }
            break;
        }
        case MPV_EVENT_PLAYBACK_RESTART: {
            vd.playerSeeking = false;
            // A video of the same format as the one before can come without a reconfig event.
            bool packed = false;
            updateStereoTag(vd, packed);
            break;
        }
        case MPV_EVENT_PROPERTY_CHANGE: {
            mpv_event_property *prop = (mpv_event_property *)event->data;
            if (strcmp(prop->name, "video-params") == 0) {
                if (prop->format == MPV_FORMAT_NODE) {
                    const QVariant videoParams = mpv::qt::node_to_variant(reinterpret_cast<mpv_node *>(prop->data));
                    auto vm = videoParams.toMap();
                    vd.pendingWidth = vm[QStringLiteral("w")].toInt();
                    vd.pendingHeight = vm[QStringLiteral("h")].toInt();
                    bool packed = false;
                    updateStereoTag(vd, packed);
                }
            } else if (strcmp(prop->name, "paused-for-cache") == 0) {
                if (vd.relayingAudio() && prop->format == MPV_FORMAT_FLAG)
                    vd.audioRelay->setBuffering(*static_cast<int *>(prop->data) != 0);
            } else if (strcmp(prop->name, "eof-reached") == 0) {
                // With keep-open, the PCM writer can hold the final partial block
                // until the next play. Flush it while the node is still playing.
                if (vd.relayingAudio() && vd.eofMode == 0 && prop->format == MPV_FORMAT_FLAG
                    && *static_cast<int *>(prop->data))
                    reloadAudioOutput(vd);
            } else if (strcmp(prop->name, "pause") == 0) {
                if (prop->format == MPV_FORMAT_FLAG) {
                    bool isPaused = *reinterpret_cast<bool *>(prop->data);
                    if (isPaused != vd.mediaIsPaused)
                        mpv::qt::set_property_async(vd.handle, QStringLiteral("pause"), vd.mediaIsPaused);
                }
            } else if (strcmp(prop->name, "duration") == 0) {
                // Without a value: nothing is loaded, or a live stream.
                vd.mediaDuration = prop->format == MPV_FORMAT_DOUBLE ? *reinterpret_cast<double *>(prop->data) : 0.;
            } else if (strcmp(prop->name, "speed") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE)
                    vd.playerSpeed = *reinterpret_cast<double *>(prop->data);
            } else if (strcmp(prop->name, "container-fps") == 0) {
                vd.playerFps = prop->format == MPV_FORMAT_DOUBLE ? *reinterpret_cast<double *>(prop->data) : 0.;
            } else if (strcmp(prop->name, "time-pos") == 0) {
                vd.playerPositionAt = std::chrono::steady_clock::now();
                vd.playerPosition = prop->format == MPV_FORMAT_DOUBLE ? *reinterpret_cast<double *>(prop->data) : 0.;
                vd.playerHasPosition = prop->format == MPV_FORMAT_DOUBLE;
                // break (not return): the rest of the queued events must still be handled.
                if (vd.mediaIsPaused)
                    break;

                if (prop->format == MPV_FORMAT_DOUBLE) {
                    if(vd.loopTimeEnabled && vd.eofMode == 0) { // Pause on loop
                        double latestPosition = *reinterpret_cast<double*>(prop->data);
                        if (latestPosition >= vd.loopTimeB) {
                            vd.mediaShouldPause = true;
                            vd.mediaIsPaused = true;
                            mpv::qt::set_property_async(vd.handle, QStringLiteral("pause"), true);
                            mpv::qt::set_property_async(vd.handle, QStringLiteral("time-pos"), vd.loopTimeB);
                            break;
                        }
                    }
                    if (vd.freeRunning) {
                        // No master time reference: a video reconfig resumes where playback is.
                        vd.timePos = *reinterpret_cast<double*>(prop->data);
                    }
                    else if (!vd.isMaster && SyncHelper::instance().variables.timeThresholdEnabled
                        && !SyncHelper::instance().variables.frameSyncEnabled && !vd.isStream) {
                        double timeToSet = vd.timePos;
                        double latestPosition = *reinterpret_cast<double*>(prop->data);
                        // We do not want to "over-force" seeks, as this will slow down and might cause continued stutter.
                        // Normally, playback is syncronized, however looping depends on seek speed.
                        // Seek speeds (thus loop speed) is faster when no audio is present, thus nodes might be faster then master.
                        // Hence, we might need to correct things after a loop, between master and nodes.
                        if (vd.timeThresholdSetSkips <= 0 && (!SyncHelper::instance().variables.timeThresholdOnLoopOnly
                            || (vd.eofMode > 1 && timeToSet < SyncHelper::instance().variables.timeThresholdOnLoopCheckTime)
                            || (vd.eofMode > 1 && timeToSet > (vd.mediaDuration - SyncHelper::instance().variables.timeThresholdOnLoopCheckTime) && (vd.mediaDuration > 0))
                            || (SyncHelper::instance().variables.loopTimeEnabled && timeToSet < (SyncHelper::instance().variables.loopTimeA + SyncHelper::instance().variables.timeThresholdOnLoopCheckTime))
                            || (SyncHelper::instance().variables.loopTimeEnabled && SyncHelper::instance().variables.loopTimeB < (timeToSet + SyncHelper::instance().variables.timeThresholdOnLoopCheckTime)))) {
                            if (SyncHelper::instance().variables.timeThreshold > 0 && (abs(latestPosition - timeToSet) > SyncHelper::instance().variables.timeThreshold)) {
                                mpv::qt::set_property_async(vd.handle, QStringLiteral("time-pos"), timeToSet);
                                vd.timeThresholdSetSkips = SyncHelper::instance().variables.timeThresholdSetSkips;
                            }
                        }
                        else if (vd.timeThresholdSetSkips > 0) {
                            vd.timeThresholdSetSkips -= 1;
                        }
                    }
                }
            } else if (strcmp(prop->name, "aid") == 0) {
                // Without a value for "no" and "auto".
                vd.selectedAudioId = prop->format == MPV_FORMAT_INT64
                    ? static_cast<int>(*reinterpret_cast<int64_t *>(prop->data)) : 0;
            } else if (strcmp(prop->name, "track-list") == 0) {
                // Live streams can add/replace tracks after FILE_LOADED (PMT updates).
                loadTracks(vd);
                if (vd.audioEnabled) {
                    // Re-apply the selection so a newly appearing track is picked up
                    // (aid=auto selects the first/default audio track when it shows up).
                    loadAudioId(vd);
                }
            }
            break;
        }

        case MPV_EVENT_END_FILE: {
            if (vd.relayingAudio())
                vd.audioRelay->reset();
            // A load that ends in an error never produced FILE_LOADED - report it so the master
            // can see which files failed to open on this node. EOF/STOP/QUIT are not loader
            // failures (with keep-open=yes an EOF just holds the last frame). An intentional
            // unload()/stop() is never a failure either.
            mpv_event_end_file *endFile = reinterpret_cast<mpv_event_end_file *>(event->data);
            const bool isError = endFile && endFile->reason == MPV_END_FILE_REASON_ERROR && !vd.intentionalStop;
            const int errCode = endFile ? endFile->error : event->error;
            const char *errStr = errCode != 0 ? mpv_error_string(errCode) : nullptr;
            {
                const std::lock_guard<std::mutex> lock(vd.loadStatusMutex);
                if (isError && !vd.streamPageError.empty()) {
                    vd.pendingLoadError = vd.streamPageError;
                } else if (isError) {
                    vd.pendingLoadError = errStr ? std::format("mpv load error: {}", errStr)
                                                 : std::string("mpv load error");
                } else {
                    vd.pendingLoadError.clear();
                }
            }
            vd.loadFailed = isError;
            if (isError) {
                std::string loadedFile;
                {
                    const std::lock_guard<std::mutex> lock(vd.loadStatusMutex);
                    loadedFile = vd.loadedFile;
                }
                sgct::Log::Error(std::format("mpv failed to load '{}': {}",
                    loadedFile, errStr ? errStr : "unknown error"));
            }
            break;
        }

        case MPV_EVENT_LOG_MESSAGE: {
            mpv_event_log_message *message = (mpv_event_log_message *)event->data;
            if (message->log_level == mpv_log_level::MPV_LOG_LEVEL_FATAL) {
                sgct::Log::Error(std::format("FATAL: {}", message->text));
            } else if (message->log_level == mpv_log_level::MPV_LOG_LEVEL_ERROR) {
                sgct::Log::Error(message->text);
            } else if (message->log_level == mpv_log_level::MPV_LOG_LEVEL_WARN) {
                sgct::Log::Warning(message->text);
            } else if (message->log_level == mpv_log_level::MPV_LOG_LEVEL_INFO) {
                sgct::Log::Info(message->text);
            } else if (message->log_level == mpv_log_level::MPV_LOG_LEVEL_V) {
                sgct::Log::Info(message->text);
            } else if (message->log_level == mpv_log_level::MPV_LOG_LEVEL_DEBUG) {
                sgct::Log::Debug(message->text);
            }
            break;
        }

        case MPV_EVENT_HOOK: {
            mpv_event_hook *hook = reinterpret_cast<mpv_event_hook *>(event->data);
            if (hook && strcmp(hook->name, "on_load") == 0 && !vd.terminate)
                resolveStreamPage(vd);
            // mpv waits for every registered hook until it is continued.
            if (hook)
                mpv_hook_continue(vd.handle, hook->id);
            break;
        }

        case MPV_EVENT_SHUTDOWN: {
            vd.terminate = true;
            break;
        }

        default: {
            // Ignore uninteresting or unknown events.
            break;
        }
        }
    }
}

bool initMPV(MpvLayer::mpvData& vd) {
    vd.handle = mpv_create();
    if (!vd.handle) {
        sgct::Log::Error("mpv context init failed");
        return false;
    }

    mpv_set_option_string(vd.handle, "vo", "libmpv");
    mpv::qt::set_frame_timing(vd.handle);
    if (vd.loggingOn) {
        mpv_set_option_string(vd.handle, "terminal", "yes");
        mpv_set_option_string(vd.handle, "msg-level", "all=v");
    }
    vd.generalLoggingApplied = SyncHelper::instance().variables.generalLoggingEnabled.load();
    mpv_request_log_messages(vd.handle, vd.generalLoggingApplied ? "debug"
        : (vd.loggingOn && !vd.logLevel.empty() ? vd.logLevel.c_str() : "error"));

    // YouTube layers (and stream layers pointed at a YouTube URL): point mpv's embedded
    // ytdl_hook.lua at the yt-dlp executable we resolved on this machine (settings entry,
    // next to C-Play.exe, working directory plugins folder, or PATH). An empty resolution
    // leaves the hook's own PATH search in charge. These are pre-init options.
    vd.isYoutubeAtInit = vd.isYoutube;
    if (vd.isYoutube) {
        const std::string ytdlPath = YtdlpResolver::resolveYtdlpPath();
        if (ytdlPath.empty()) {
            sgct::Log::Warning("YouTube stream: yt-dlp not found (Settings -> Playback -> yt-dlp path, next to C-Play.exe, <working directory>/plugins/, or on PATH). Letting ytdl_hook search PATH itself.");
        } else {
            sgct::Log::Info(std::format("YouTube stream: using yt-dlp at '{}'.", ytdlPath));
        }
        std::vector<std::string> opts;
        if (!ytdlPath.empty())
            opts.push_back("ytdl_hook-ytdl_path=" + ytdlPath);
        const std::string ytdlFormat = StreamSettings::ytdlFormat().toStdString();
        if (!ytdlFormat.empty())
            opts.push_back("ytdl_hook-ytdl-format=" + ytdlFormat);
        if (!opts.empty()) {
            std::string scriptOpts;
            for (size_t i = 0; i < opts.size(); ++i) {
                if (i != 0)
                    scriptOpts += ",";
                scriptOpts += opts[i];
            }
            mpv_set_option_string(vd.handle, "script-opts", scriptOpts.c_str());
        }
    }

    // Some minor options can only be set before mpv_initialize().
    if (mpv_initialize(vd.handle) < 0) {
        sgct::Log::Error("mpv init failed");
        mpv_destroy(vd.handle);
        vd.handle = nullptr;
        return false;
    }

    // Set EOF mode
    if (vd.eofMode == 0) { // Pause
        mpv::qt::set_property_async(vd.handle, QStringLiteral("keep-open"), QStringLiteral("yes"), vd.loggingOn);
        mpv::qt::set_property_async(vd.handle, QStringLiteral("loop-file"), QStringLiteral("no"), vd.loggingOn);
    }
    else if (vd.eofMode == 1) { // Continue
        mpv::qt::set_property_async(vd.handle, QStringLiteral("keep-open"), QStringLiteral("no"), vd.loggingOn);
        mpv::qt::set_property_async(vd.handle, QStringLiteral("loop-file"), QStringLiteral("no"), vd.loggingOn);
    }
    else { // Loop
        mpv::qt::set_property_async(vd.handle, QStringLiteral("keep-open"), QStringLiteral("yes"), vd.loggingOn);
        mpv::qt::set_property_async(vd.handle, QStringLiteral("loop-file"), QStringLiteral("inf"), vd.loggingOn);
    }

    //Set Loop time
    if (vd.loopTimeEnabled && vd.eofMode == 2) {
        mpv::qt::set_property_async(vd.handle, QStringLiteral("ab-loop-a"), vd.loopTimeA, vd.loggingOn);
        mpv::qt::set_property_async(vd.handle, QStringLiteral("ab-loop-b"), vd.loopTimeB, vd.loggingOn);
    }
    else {
        mpv::qt::set_property_async(vd.handle, QStringLiteral("ab-loop-a"), QStringLiteral("no"), vd.loggingOn);
        mpv::qt::set_property_async(vd.handle, QStringLiteral("ab-loop-b"), QStringLiteral("no"), vd.loggingOn);
    }

    // Set if we support video or not (enabled by default)
    if (!vd.supportVideo) {
        mpv::qt::set_property(vd.handle, QStringLiteral("vid"), QStringLiteral("no"), vd.loggingOn);
    }

    // Set specific values if stream. YouTube content (dedicated layer or URL) is VOD: the
    // live-stream low-latency profile and untimed demuxing cause audio drift there, so
    // they are skipped.
    if (vd.isStream && !vd.isYoutube) {
        mpv::qt::set_property(vd.handle, QStringLiteral("profile"), QStringLiteral("low-latency"), vd.loggingOn);
        mpv::qt::set_property(vd.handle, QStringLiteral("untimed"), QStringLiteral(""), vd.loggingOn);
    }
    // Stream layers accept a web player page as their path (resolveStreamPage()). Priority
    // 5 runs before ytdl_hook's on_load (10); YouTube pages are left to it.
    if (vd.isStream)
        mpv_hook_add(vd.handle, 0, "on_load", 5);

    // Set audio properties
    if (vd.audioEnabled) {
        mpv::qt::set_property(vd.handle, QStringLiteral("aid"), QStringLiteral("auto"), vd.loggingOn);
        mpv::qt::set_property(vd.handle, QStringLiteral("volume-max"), QStringLiteral("100"), vd.loggingOn);

        applyAudioOutput(vd);
    }
    else {
        mpv::qt::set_property(vd.handle, QStringLiteral("aid"), QStringLiteral("no"), vd.loggingOn);
    }

    applyJackOptions(vd);

    // Load mpv configurations
    loadGlobalConfigurations(vd.handle, vd.isMaster, vd.loggingOn);

    // Apply per-layer options (after global settings so they take precedence)
    std::string layerOptionsPath = mpvOptionsFilePath(vd);
    if (!layerOptionsPath.empty()) {
        mpv::qt::load_configurations(vd.handle, QString::fromStdString(layerOptionsPath), vd.loggingOn);
    }
    vd.mpvOptionsNameApplied = vd.mpvOptionsName;
    vd.mpvOptionsApplied = true;

    if (vd.supportVideo) {
        if (vd.allowDirectRendering) {
            // Run with direct rendering if requested
            if (mpv::qt::get_property(vd.handle, QStringLiteral("vd-lavc-dr")).toBool()) {
                vd.advancedControl = 1;
                vd.reconfigsBeforeUpdate = 0;
            }
            else {
                vd.advancedControl = 0;
                vd.reconfigsBeforeUpdate = 0;
            }
        }
        else {
            // Do not allow direct rendering (EVER).
            mpv::qt::set_property(vd.handle, QStringLiteral("vd-lavc-dr"), QStringLiteral("no"), vd.loggingOn);
            vd.advancedControl = 0;
            vd.reconfigsBeforeUpdate = 0;
        }
    }

    // Observe media parameters
    if (vd.supportVideo) {
        mpv_observe_property(vd.handle, 0, "video-params", MPV_FORMAT_NODE);
    }
    mpv_observe_property(vd.handle, 0, "pause", MPV_FORMAT_FLAG);
    if (vd.audioRelay && vd.isMaster) {
        mpv_observe_property(vd.handle, 0, "paused-for-cache", MPV_FORMAT_FLAG);
        mpv_observe_property(vd.handle, 0, "eof-reached", MPV_FORMAT_FLAG);
    }
    mpv_observe_property(vd.handle, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(vd.handle, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(vd.handle, 0, "speed", MPV_FORMAT_DOUBLE);
    if (!vd.isMaster)
        mpv_observe_property(vd.handle, 0, "container-fps", MPV_FORMAT_DOUBLE);
    // Live streams (e.g. TS multicast) can report their tracks after FILE_LOADED;
    // re-read the track list whenever it changes so hasAudio() stays accurate.
    mpv_observe_property(vd.handle, 0, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(vd.handle, 0, "aid", MPV_FORMAT_INT64);
    return true;
}

auto runMpvAsync = [](MpvLayer::mpvData& data, BaseLayer::RenderParams& rp) {
    data.threadRunning = true;
    // An error in here must not end the program (see guardedThread()); this thread has to go on.
    const auto logErrors = [](const auto &function) {
        try {
            return function();
        } catch (const std::exception &e) {
            sgct::Log::Error(std::format("Error in the thread of a video player: {}", e.what()));
        }
        return false;
    };
    const bool initialized = logErrors([&] { return initMPV(data); });
    data.mpvInitialized = initialized;
    data.initializationDone = true;
    data.initializationCondition.notify_all();
    if (initialized) {
        while (!data.terminate) {
            logErrors([&] {
                on_mpv_events(data, rp);
                return true;
            });
        }
    }
    data.threadDone = true;
    data.threadRunning = false;
    data.initializationCondition.notify_all();
};

MpvLayer::MpvLayer(gl_adress_func_v1 opa,
    bool allowDirectRendering,
    bool loggingOn,
    std::string logLevel,
    onFileLoadedCallback flc) {
    m_openglProcAdr = opa;
    m_data.allowDirectRendering = allowDirectRendering;
    m_data.loggingOn = loggingOn;
    m_data.logLevel = std::move(logLevel);
    m_data.fileLoadedCallback = flc;
    m_data.jackAudio = jackAudioRoutingSupported() && AudioSettings::jackAudioRoutingByDefault();

    // Unique per process and layer: master and nodes may share one JACK server.
    static std::atomic_int jackLayerCount{0};
    const std::string jackId = std::format("{}-{}", QCoreApplication::applicationPid(), ++jackLayerCount);
    m_data.jackClientName = "cplay-mix-" + jackId;
    m_data.jackMpvName = "cplay-mpv";
}

MpvLayer::~MpvLayer() {
    releaseJackNumber();
}

void MpvLayer::releaseJackNumber() {
    if (m_jackNumber == 0)
        return;
    const std::lock_guard<std::mutex> lock(jackNumbersMutex);
    jackNumbersInUse[m_jackType].erase(m_jackNumber);
    m_jackNumber = 0;
}

void MpvLayer::setJackName(const std::string& name) {
    releaseJackNumber();
    m_data.jackMpvName = name;
}

void MpvLayer::initialize() {
    m_hasInitialized = true;
    m_data.isMaster = isMaster();
    m_data.layerType = static_cast<int>(type());
    if (m_jackNumber == 0) {
        m_jackType = QString::fromStdString(typeName()).toLower().toStdString();
        m_jackNumber = acquireJackNumber(m_jackType);
        m_data.jackMpvName = std::format("cplay-{}-layer-{}", m_jackType, m_jackNumber);
    }
}

void MpvLayer::initializeMpv() {
    // Decide once, before the mpv thread (and initMPV) starts, whether this layer resolves
    // through ytdl_hook/yt-dlp: the script-opts and the low-latency/untimed skip are
    // pre-initialization decisions.
    m_data.isYoutube = usesYtdl() || (m_data.isStream && YtdlpResolver::isYouTubeUrl(effectiveFilePath()));
    // Run MPV on another thread
    if (!m_data.threadRunning && !m_data.trd) {
        // The destination can change while a file is playing. Prepare the relay
        // before starting mpv, but only open its pipe when both switches are on.
        if (isMaster() && supportsNodeStreamAudio() && !m_data.audioRelay)
            m_data.audioRelay = std::make_shared<nodeaudio::LayerAudioRelay>();
        m_data.initializationDone = false;
        m_data.mpvInitialized = false;
        m_data.threadDone = false;
        m_data.terminate = false;
        m_data.threadRunning = true;
        m_data.trd = std::make_unique<std::thread>(runMpvAsync, std::ref(m_data), std::ref(renderData));
    }
}

void MpvLayer::initializeGL() {
}

std::shared_ptr<MpvLayer::PlayerAccess> MpvLayer::telemetryPlayer() {
    if (!m_telemetryPlayer) {
        m_telemetryPlayer = std::make_shared<PlayerAccess>();
        m_telemetryPlayer->handle = m_data.handle;
    }
    return m_telemetryPlayer;
}

void MpvLayer::cleanup() {
    if (m_telemetryPlayer) {
        const std::lock_guard<std::mutex> lock(m_telemetryPlayer->mutex);
        m_telemetryPlayer->handle = nullptr;
    }
    m_telemetryPlayer.reset();
    m_jackInput.reset();
    m_data.terminate = true;
    if (m_data.mpvInitialized && m_data.handle) {
        mpv::qt::command_async(m_data.handle, QStringList() << QStringLiteral("quit"));
        mpv_wakeup(m_data.handle);
    }

    if (m_data.trd) {
        if (m_data.trd->joinable()) {
            m_data.trd->join();
        }
        m_data.trd.reset();
    }

    if (m_data.handle) {
        mpv_destroy(m_data.handle);
        m_data.handle = nullptr;
    }
    if (m_data.audioRelay)
        m_data.audioRelay->shutdown();
    m_data.mpvInitialized = false;
    m_data.threadRunning = false;
    m_data.threadDone = true;
}

void MpvLayer::updateFrame() {
}

bool MpvLayer::ready() const {
    return false;
}

bool MpvLayer::hasTexture() const {
    return true;
}

void MpvLayer::initializeAndLoad(std::string filePath) {
    if (!m_data.mpvInitialized) {
        // The explicit path (not the synced one) is what loadFile() below will open.
        m_data.isYoutube = usesYtdl() || (m_data.isStream && YtdlpResolver::isYouTubeUrl(filePath));
        initializeMpv();

        std::unique_lock<std::mutex> lock(m_data.initializationMutex);
        m_data.initializationCondition.wait(lock, [this]() {
            return m_data.initializationDone.load();
        });
        if (!m_data.mpvInitialized) {
            return;
        }
    }

    if (!m_data.mpvInitializedGL) {
        m_mainVideo = true;
        initializeGL();
    }

    loadFile(filePath);
}

void MpvLayer::unload() {
    if (m_data.loadedFile.empty())
        return;
    m_data.loadCount++;

    sgct::Log::Info(std::format("Unloading file from mpv: {}", m_data.loadedFile));
    if (m_data.mpvInitialized && m_data.handle) {
        // The END_FILE this stop produces is not a load failure, even if an in-flight
        // load (e.g. a failing yt-dlp resolution) is aborted by it.
        m_data.intentionalStop = true;
        mpv::qt::command_async(m_data.handle, QStringList() << QStringLiteral("stop"));
    }
    {
        const std::lock_guard<std::mutex> lock(m_data.tracksMutex);
        m_data.audioTracks.clear();
    }
    m_data.updateRendering = false;
    {
        const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
        m_data.loadedFile.clear();
        m_data.fileLoaded = false;
        m_data.pendingLoadError.clear();
        m_data.loadRequestedTime = {};
    }
    m_data.loadFailed = false;
}

void MpvLayer::update(bool updateRendering) {
    std::lock_guard<std::mutex> lock(m_updateMutex);

    if (!m_data.mpvInitialized) {
        initializeMpv();
    }
    else {
        if (!m_data.mpvInitializedGL) {
            if (!readyForGL())
                return;
            initializeGL();
        }

        const std::string effectivePath = effectiveFilePath();
        if (effectivePath.empty()) {
            // No media for this machine: unload anything previously loaded so the layer stops rendering.
            if (!m_data.loadedFile.empty()) {
                unload();
            }
        } else if (m_data.loadedFile != effectivePath) {
            loadFile(effectivePath);
        } else if (m_data.audioRelay) {
            updateAudioRelay();
        }

        if (!isMaster()) {
            const bool wasPaused = m_data.mediaIsPaused;
            setTimePause(m_data.mediaShouldPause, false);
            const SyncHelper::SyncVariables& v = SyncHelper::instance().variables;
            m_data.freeRunning = receiveOnNodesOnlyActive() && !m_data.isStream;
            if (m_data.freeRunning) {
                // The master does not play the media, so the position it sends is not
                // where playback is: follow explicit seeks only.
                if (m_data.timeIsDirty)
                    setTimePosition(m_data.timeToSet, true);
            } else if (v.frameSyncEnabled) {
                updateFrameSyncSettings();
                // Keep timePos current; the video-reconfig handler seeks to it.
                setTimePosition(m_data.timeToSet, false);
                if (wasPaused && !m_data.mediaIsPaused) {
                    m_frameSyncNeedsSettle = true;
                }
                if (m_catchUp.waiting()) {
                    // Held paused where the master will be soon; the corrections follow then.
                } else if (m_data.timeIsDirty) {
                    // Explicit master seek (e.g. start from 0): follow it directly.
                    frameSyncSeek(m_data.timeToSet, v.playbackSpeed);
                } else if (!m_data.mediaIsPaused) {
                    if (!m_data.loadedFile.empty() && m_data.playerHasPosition)
                        applyFrameSyncCorrection(m_data.timeToSet, m_data.currentPosition(), v.playbackSpeed);
                }
            } else {
                setTimePosition(m_data.timeToSet, m_data.timeIsDirty);
            }
            m_data.timeIsDirty = false;
            if (m_data.typePropertiesDecode) {
                enableAudio(m_data.audioEnabled_Dec);
                setLoadAudioInVidFolder(m_data.loadAudioInVidFolder_Dec);
                setAudioId(m_data.audioId_Dec);
                setVolume(m_data.volume_Dec);
                setVolumeMute(m_data.volumeMute_Dec);
                setEOFMode(m_data.eofMode_Dec);
                setLoopTime(m_data.loopTimeA_Dec, m_data.loopTimeB_Dec, m_data.loopTimeEnabled_Dec);
                setMpvOptionsName(m_data.mpvOptionsName_Dec);
                setJackAudioRouting(m_data.jackAudio_Dec);
                m_data.typePropertiesDecode = false;
            }
        }

        if (updateRendering) {
            updateFrame();
        }
    }
}

void MpvLayer::start() {
    if (ready() && m_data.mediaIsPaused) {
        // Apply this layer's audio setting on start so auto-selected tracks (e.g. a stream's
        // Opus audio) are picked up without requiring a pause/resume cycle. The paint loop
        // only does this when it is the one performing the start; an explicit start() call
        // (e.g. from QML right after the layer becomes visible) would otherwise leave mpv
        // with aid=no and no audio track selected.
        if (isMaster()) {
            enableAudio(AudioSettings::enableAudioOnMaster());
        }
        if (isAudioEnabled()) {
            setAudioId(m_data.audioId);
        }
        if (m_data.loopTimeEnabled) {
            setPosition(m_data.loopTimeA);
        }
        else {
            setPosition(0);
        }
        setPause(false);
    }
}

void MpvLayer::stop() {
    if(ready() && !m_data.mediaIsPaused) {
        setPause(true);
    }
}

bool MpvLayer::pause() {
    return m_data.mediaIsPaused;
}

void MpvLayer::setPause(bool pause) {
    if (isMaster()) {
        setTimePause(pause, false);
        m_data.mediaShouldPause = pause;
    }
}

double MpvLayer::mpvData::currentPosition() const {
    const double reported = playerPosition;
    if ((supportVideo && hasVideo) || !playerHasPosition || playerSeeking || mediaIsPaused)
        return reported;
    // No longer than between two reports: then playback has stopped, e.g. to load more data.
    const std::chrono::duration<double> since = std::chrono::steady_clock::now() - playerPositionAt.load();
    const double now = reported + std::clamp(since.count(), 0., 0.1) * playerSpeed;
    const double end = loopTimeEnabled && loopTimeB > 0. ? loopTimeB : mediaDuration.load();
    return end > reported ? std::min(now, end) : now;
}

double MpvLayer::position() {
    if (m_data.handle && !m_data.loadedFile.empty())
        return m_data.currentPosition();
    else
        return 0.0;
}

void MpvLayer::setPosition(double value) {
    if (isMaster() && !m_data.isStream) {
        setTimePosition(value, isMaster());
        std::lock_guard lock(m_data.seekMutex);
        m_data.timeToSet = value;
        m_data.timeIsDirty = true;
    }
}

double MpvLayer::duration() {
    if (m_data.handle && !m_data.loadedFile.empty())
        return m_data.mediaDuration;
    else
        return 0.0;
}

double MpvLayer::remaining() {
    return std::max(0.0, MpvLayer::duration() - MpvLayer::position());
}

bool MpvLayer::hasAudio() const {
    const std::lock_guard<std::mutex> lock(const_cast<mpvData&>(m_data).tracksMutex);
    return !m_data.audioTracks.empty();
}

int MpvLayer::audioId() {
    if (m_data.mpvInitialized && m_data.handle && hasLoadedFile(m_data)) {
        // "no" (e.g. audio plays on the nodes) and "auto" both convert to 0.
        // Saving that as a track id leaves mpv with no audio on the next load.
        const int selected = m_data.selectedAudioId;
        if (selected > 0)
            return selected;
    }
    return m_data.audioId;
}

void MpvLayer::setAudioId(int value) {
    // Track ids start at one. Ignore zero from older presentations.
    // mpv reports a switch a moment later, so a request for another track counts too.
    if (value <= 0 || (value == audioId() && (m_data.audioId <= 0 || m_data.audioId == value))) {
        return;
    }

    m_data.audioId = value;
    // With audio disabled, selecting a track would turn the audio back on.
    if (m_data.audioEnabled && m_data.handle && hasLoadedFile(m_data)) {
        loadAudioId(m_data);
    }

    if (isMaster() && AudioSettings::enableAudioOnNodes())
        setNeedSync();
}

bool MpvLayer::mpvData::relayingAudio() const {
    return mpvInitialized && audioRelay && audioRelay->active();
}

void MpvLayer::updateAudioRelay(bool reapply) {
    if (!m_data.audioRelay || !isMaster() || !m_data.mpvInitialized)
        return;
    const bool wanted = nodeStreamOutputEnabled() && !masterPlaceholderEnabled() && AudioSettings::enableAudioOnNodes();
    const bool changed = wanted != m_data.audioRelay->requested();
    if (!changed && !(wanted && reapply))
        return;

    // Change the audio destination without reopening the file or URL.
    if (changed) {
        mpv_set_property_string(m_data.handle, "mute", "yes");
        // A live audio track can reopen the driver as each option changes.
        // Select it again below once the PCM pipe is the only destination.
        if (wanted && !reapply)
            enableAudio(false);
    }
    m_data.audioRelay->configure(m_data.handle, wanted);
    if (changed && (!reapply || !wanted)) {
        const char *args[] = { "ao-reload", nullptr };
        // Close the reader only after mpv has closed the old writer.
        if (mpv_command(m_data.handle, args) >= 0 && !wanted)
            m_data.audioRelay->shutdown();
    }
    enableAudio(AudioSettings::enableAudioOnMaster());
    applyAudioOutput(m_data);
    if (!m_data.relayingAudio())
        mpv::qt::set_property(m_data.handle, QStringLiteral("volume"), m_data.volume, m_data.loggingOn);
}

void MpvLayer::encodeNodeStreamAudio(std::vector<std::byte>& data) {
    if (!m_data.mpvInitialized || !m_data.audioRelay)
        return;
    // A later switch to direct playback must sync the current position, not an
    // explicit seek that the master has already performed while streaming.
    {
        std::lock_guard lock(m_data.seekMutex);
        m_data.timeIsDirty = false;
    }
    const bool sending = m_data.relayingAudio() && AudioSettings::enableAudioOnNodes();
    const bool monitor = sending && AudioSettings::enableAudioOnMaster();
    if (!monitor && m_nodeStreamAudio)
        m_nodeStreamAudio->clear();
    if (!sending)
        return;
    unsigned int pos = static_cast<unsigned int>(data.size());
    m_data.audioRelay->encode(data, identifier(), m_data.mediaIsPaused,
                              m_data.volumeMute ? 0 : m_data.volume);
    if (monitor && pos < data.size()) {
        if (!m_nodeStreamAudio)
            m_nodeStreamAudio = std::make_unique<nodeaudio::LayerAudioOutput>(identifier());
        m_nodeStreamAudio->receive(*this, data, pos);
    }
}

void MpvLayer::enableAudio(bool enabled) {
    // Disabling the master's speakers must not deselect the track being relayed.
    enabled = enabled || m_data.relayingAudio();
    if (m_data.audioEnabled == enabled)
        return;

    m_data.audioEnabled = enabled;

    if (!m_data.mpvInitialized)
        return;

    // This will also be triggered on mpv initialization
    if (enabled) {
        applyAudioOutput(m_data);
        mpv::qt::set_property(m_data.handle, QStringLiteral("volume-max"), QStringLiteral("100"), m_data.loggingOn);
        mpv::qt::set_property(m_data.handle, QStringLiteral("volume"), m_data.relayingAudio() ? 100 : m_data.volume, m_data.loggingOn);
        // The selected track (audioId, or the file-based selection of node media folders); "auto" when none.
        loadAudioId(m_data);
    }
    else {
        mpv::qt::set_property(m_data.handle, QStringLiteral("aid"), QStringLiteral("no"), m_data.loggingOn);
    }
}

std::vector<Track> MpvLayer::audioTracks() {
    if (m_data.handle && !m_data.loadedFile.empty()) {
        // The player's own thread keeps the list, on every change of it.
        const std::lock_guard<std::mutex> lock(m_data.tracksMutex);
        return m_data.audioTracks;
    }
    else {
        return {};
    }
}

void MpvLayer::updateAudioOutput() {
    // start() deselects audio on a silent master. Re-enable the track when
    // switching to master playback while a video is already running.
    if (isMaster() && (m_data.isYoutube || type() == VIDEO) && !m_data.audioEnabled && AudioSettings::enableAudioOnMaster()) {
        enableAudio(true);
    }
    else if (m_data.mpvInitialized) {
        applyAudioOutput(m_data);
    }
#ifdef CPLAY_JACK_AUDIO_INPUT
    if (m_jackInput)
        m_jackInput->requestRecheck(); // output device or audio mapping changed
#endif
}

bool MpvLayer::jackAudioRoutingSupported() {
#ifdef CPLAY_JACK_AUDIO_INPUT
    return true;
#else
    return false;
#endif
}

bool MpvLayer::jackAudioRouting() const {
    return m_data.jackAudio;
}

void MpvLayer::setJackAudioRouting(bool enabled) {
    if (!jackAudioRoutingSupported() || m_data.jackAudio == enabled)
        return;

    m_data.jackAudio = enabled;
    if (m_data.mpvInitialized && m_data.handle) {
        applyJackOptions(m_data);
        reloadAudioOutput(m_data);
    }

    if (isMaster())
        setNeedSync();
}

bool MpvLayer::hasAudioLevels() const {
    return m_data.jackAudio;
}

void MpvLayer::updateAudioSpatialSource() {
    BaseLayer::updateAudioSpatialSource();
#ifdef CPLAY_JACK_AUDIO_INPUT
    // The JACK input exists while mpv's audio is routed to it and audio plays on this machine.
    if (!m_data.jackAudio || !m_data.audioEnabled || !m_data.mpvInitialized || m_data.relayingAudio()) {
        m_jackInput.reset();
        return;
    }
    if (!m_jackInput)
        m_jackInput = std::make_unique<cplay::audio::JackAudioInput>(*this, m_data.jackClientName);
    if (m_jackInput->update()) {
        // New input ports: mpv reconnects when its audio output reopens.
        reloadAudioOutput(m_data);
    }
#endif
}

void MpvLayer::setVolume(int v, bool storeLevel) {
    if (storeLevel) {
        m_volume = v;
    }

    if (m_data.volume == v)
        return;

    m_data.volume = v;
    if (m_data.mpvInitialized && !m_data.relayingAudio()) {
        // mpv can take half a second to answer while it opens a file.
        mpv::qt::set_property_async(m_data.handle, QStringLiteral("volume"), v, m_data.loggingOn);
    }

    if (isMaster() && AudioSettings::enableAudioOnNodes())
        setNeedSync();
}

void MpvLayer::setVolumeMute(bool v) {
    if (m_data.volumeMute == v)
        return;

    m_data.volumeMute = v;
    if (m_data.mpvInitialized && !m_data.relayingAudio()
        && (isMaster() ? AudioSettings::enableAudioOnMaster() : m_data.audioEnabled))
        mpv::qt::set_property_async(m_data.handle, QStringLiteral("mute"), v, m_data.loggingOn);

    if (isMaster() && AudioSettings::enableAudioOnNodes())
        setNeedSync();
}

void MpvLayer::setLoadAudioInVidFolder(bool v) {
    if (m_data.loadAudioInVidFolder == v)
        return;

    if (m_data.mpvInitialized) {
        m_data.loadAudioInVidFolder = v;
        QString loadAudioInVidFolder = m_data.loadAudioInVidFolder ? QStringLiteral("all") : QStringLiteral("no");
        mpv::qt::set_property(m_data.handle, QStringLiteral("audio-file-auto"), loadAudioInVidFolder, m_data.loggingOn);
    }

    if (isMaster() && AudioSettings::enableAudioOnNodes())
        setNeedSync();
}

void MpvLayer::encodeTypeAlways(std::vector<std::byte>& data) {
    sgct::serializeObject(data, m_data.mediaShouldPause.load());
    double target;
    bool seek;
    {
        std::lock_guard lock(m_data.seekMutex);
        target = m_data.timeToSet;
        seek = std::exchange(m_data.timeIsDirty, false);
    }
    sgct::serializeObject(data, seek ? target : position());
    sgct::serializeObject(data, seek);
}

void MpvLayer::decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    bool paused = false;
    sgct::deserializeObject(data, pos, paused);
    m_data.mediaShouldPause = paused;
    cplay::sync::readPosition(data, pos, m_data.timeToSet, m_data.timeIsDirty);
}

void MpvLayer::encodeTypeProperties(std::vector<std::byte>& data) {
    const bool audioOnNodes = AudioSettings::enableAudioOnNodes();
    sgct::serializeObject(data, audioOnNodes);
    if (audioOnNodes) {
        sgct::serializeObject(data, m_data.loadAudioInVidFolder);
        sgct::serializeObject(data, m_data.audioId);
        sgct::serializeObject(data, m_data.volume);
        sgct::serializeObject(data, m_data.volumeMute);
    }
    sgct::serializeObject(data, m_data.eofMode);
    sgct::serializeObject(data, m_data.loopTimeEnabled);
    sgct::serializeObject(data, m_data.loopTimeA);
    sgct::serializeObject(data, m_data.loopTimeB);
    sgct::serializeObject(data, m_data.mpvOptionsName.get());
    sgct::serializeObject(data, m_data.jackAudio);
}

void MpvLayer::decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    sgct::deserializeObject(data, pos, m_data.audioEnabled_Dec);
    if (m_data.audioEnabled_Dec) {
        sgct::deserializeObject(data, pos, m_data.loadAudioInVidFolder_Dec);
        sgct::deserializeObject(data, pos, m_data.audioId_Dec);
        sgct::deserializeObject(data, pos, m_data.volume_Dec);
        sgct::deserializeObject(data, pos, m_data.volumeMute_Dec);
    }
    sgct::deserializeObject(data, pos, m_data.eofMode_Dec);
    sgct::deserializeObject(data, pos, m_data.loopTimeEnabled_Dec);
    sgct::deserializeObject(data, pos, m_data.loopTimeA_Dec);
    sgct::deserializeObject(data, pos, m_data.loopTimeB_Dec);
    sgct::deserializeObject(data, pos, m_data.mpvOptionsName_Dec);
    sgct::deserializeObject(data, pos, m_data.jackAudio_Dec);
    m_data.typePropertiesDecode = true;
}

void MpvLayer::loadFile(std::string filePath, bool reload) {
    if (m_data.mpvInitialized && !filePath.empty() && (reload || m_data.loadedFile != filePath)) {
        sgct::Log::Info(std::format("Loading new file with mpv: {}", filePath));
        m_data.loadCount++;
        m_data.reconfigs = 0;
        m_data.updateRendering = false;
        m_data.heldPosition = -1.;
        {
            const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
            m_data.loadedFile = filePath;
        }
        m_frameSyncSeekPending = false;
        m_frameSyncNeedsSettle = true;
        {
            const std::lock_guard<std::mutex> lock(m_data.tracksMutex);
            m_data.audioTracks.clear();
        }
        // Keep the YouTube flag in sync with what we are actually about to open (the path
        // can change between loads; initMPV only reads it at initialization time).
        const bool newIsYoutube = usesYtdl() || (m_data.isStream && YtdlpResolver::isYouTubeUrl(filePath));
        if (newIsYoutube != m_data.isYoutubeAtInit) {
            // ytdl_hook script-opts and the low-latency/untimed skip are pre-initialization
            // decisions: a layer re-pointed at (or away from) YouTube after mpv started keeps
            // the old configuration until the layer is re-created.
            sgct::Log::Warning(std::format("Stream layer switched {} YouTube on a live mpv handle - "
                "yt-dlp options / low-latency settings were fixed at initialization. Re-create the "
                "layer (or restart C-Play) for full effect.",
                newIsYoutube ? "to" : "away from"));
        }
        m_data.isYoutube = newIsYoutube;

        // A new load attempt starts - the previous FILE_LOADED / failure no longer applies.
        {
            const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
            m_data.fileLoaded = false;
            m_data.pendingLoadError.clear();
            m_data.loadRequestedTime = std::chrono::steady_clock::now();
        }
        m_data.loadFailed = false;
        m_data.intentionalStop = false;
        m_data.hasVideo = true;
        m_data.taggedStereoMode = -1;
        m_data.taggedRightEyeFirst = false;

        // Re-apply global settings first, then the layer-specific options,
        // so options persist across file loads (mpv may reset them per file).
        m_data.mpvOptionsApplied = false;
        applyMpvOptions();

        // Build command options list (mirrors MpvObject::loadItem behavior)
        QStringList optionsList;
        for (const std::string &option : loadFileOptions(filePath)) {
            optionsList << QString::fromStdString(option);
        }
        // After the others: the last start option counts.
        if (const Resume resume = std::exchange(m_resume, {}); resume.file == filePath && resume.position > 0.)
            optionsList << QString::fromStdString(std::format("start={:.6f}", resume.position));

        QString options = optionsList.join(QStringLiteral(","));

        QStringList newCommand = QStringList() << QStringLiteral("loadfile")
                                                   << QString::fromStdString(filePath);
        if (!options.isEmpty()) {
            newCommand << QStringLiteral("replace");
#if MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 3)
            newCommand << QStringLiteral("0");
#endif
            newCommand << options;
        }
        mpv::qt::command_async(m_data.handle, newCommand);
    }
}

std::vector<std::string> MpvLayer::loadFileOptions(const std::string &filePath) const {
    std::vector<std::string> options;

    std::vector<std::string> audioFiles;
    {
        const std::lock_guard<std::mutex> lock(m_data.audioSelectMutex);
        audioFiles = m_data.audioFiles;
    }
    if (!audioFiles.empty()) {
        // Node media folder: exactly these audio files (minus the opened file itself, for an
        // audio-only node), and no automatic loading of other audio files from the folder.
        // %<bytes>% quotes the value, as paths can contain commas.
        std::string value;
        for (const auto &f : audioFiles) {
            if (f == filePath)
                continue;
            if (!value.empty()) {
#ifdef WIN32
                value += ';';
#else
                value += ':';
#endif
            }
            value += f;
        }
        options.push_back("audio-file-auto=no");
        if (!value.empty())
            options.push_back(std::format("audio-files=%{}%{}", value.size(), value));
    }
    // Apply optional separate audio file via loadfile command
    else if (const std::string audioFile = m_data.audioFile; !audioFile.empty()) {
        options.push_back(std::format("audio-file=%{}%{}", audioFile.size(), audioFile));
    }
    if (m_data.videoDisabled)
        options.push_back("vid=no");
    if (m_loadStart > 0.)
        options.push_back(std::format("start={:.6f}", m_loadStart));
    return options;
}

std::string MpvLayer::loadedFile() {
    const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
    return m_data.loadedFile;
}

void MpvLayer::collectLoadStatus() {
    if (!m_data.mpvInitialized || !m_data.handle)
        return;

    std::string path;
    std::string error;
    {
        const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
        path = m_data.loadedFile;
        error = m_data.pendingLoadError;
        if (error.empty() && !path.empty() && !m_data.fileLoaded) {
            // Idle-active cross-check: the load was requested but mpv never got past its idle
            // state within the grace window - the file is missing or unopenable. Live streams
            // are excluded: a slow connection must not be reported as a failure (a hard
            // failure still arrives as END_FILE reason=error).
            const auto now = std::chrono::steady_clock::now();
            if (!m_data.isStream && m_data.loadRequestedTime.time_since_epoch().count() != 0 &&
                now - m_data.loadRequestedTime > kMpvLoadFailureGrace) {
                int idleActive = 0;
                if (mpv_get_property(m_data.handle, "idle-active", MPV_FORMAT_FLAG, &idleActive) >= 0 &&
                    idleActive) {
                    error = "not found / could not open";
                }
            }
        }
    }

    if (path.empty() || error.empty())
        clearLoadError();
    else
        setLoadError(path, error);
}

MpvLayer::LoadProgress MpvLayer::loadProgress() {
    if (!m_data.mpvInitialized || !m_data.handle)
        return LoadProgress::Loading;
    if (m_data.loadFailed)
        return LoadProgress::Failed;

    bool fileLoaded = false;
    bool pastGrace = false;
    {
        const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
        fileLoaded = m_data.fileLoaded;
        pastGrace = !fileLoaded && !m_data.loadedFile.empty() && !m_data.isStream
            && m_data.loadRequestedTime.time_since_epoch().count() != 0
            && std::chrono::steady_clock::now() - m_data.loadRequestedTime > kMpvLoadFailureGrace;
    }
    if (!fileLoaded) {
        // Same idle-active cross-check as collectLoadStatus(): mpv never left idle after the
        // grace window, so the file is missing or unopenable.
        int idleActive = 0;
        if (pastGrace && mpv_get_property(m_data.handle, "idle-active", MPV_FORMAT_FLAG, &idleActive) >= 0
            && idleActive)
            return LoadProgress::Failed;
        return LoadProgress::Loading;
    }
    return m_data.updateRendering || !m_data.hasVideo ? LoadProgress::Ready : LoadProgress::Loading;
}

bool MpvLayer::renderingIsOn() const {
    return m_data.updateRendering;
}

int MpvLayer::eofMode() const {
    return m_data.eofMode;
}

void MpvLayer::setEOFMode(int eofMode) {
    if (eofMode != m_data.eofMode) {
        m_data.eofMode = eofMode;

        if (m_data.mpvInitialized) {
            if (m_data.eofMode == 0) { // Pause
                mpv::qt::set_property_async(m_data.handle, QStringLiteral("keep-open"), QStringLiteral("yes"));
                mpv::qt::set_property_async(m_data.handle, QStringLiteral("loop-file"), QStringLiteral("no"));
            }
            else if (m_data.eofMode == 1) { // Continue
                mpv::qt::set_property_async(m_data.handle, QStringLiteral("keep-open"), QStringLiteral("no"));
                mpv::qt::set_property_async(m_data.handle, QStringLiteral("loop-file"), QStringLiteral("no"));
            }
            else { // Loop
                mpv::qt::set_property_async(m_data.handle, QStringLiteral("keep-open"), QStringLiteral("yes"));
                mpv::qt::set_property_async(m_data.handle, QStringLiteral("loop-file"), QStringLiteral("inf"));
            }
            if (loopTimeEnabled())
                setLoopTime(loopTimeA(), loopTimeB(), loopTimeEnabled());
        }

        if (isMaster())
            setNeedSync();
    }
}

void MpvLayer::setTimePause(bool paused, bool updateTime) {
    m_masterPaused = paused;
    if (m_catchUp.waiting() && !paused)
        return; // updateCatchUp() starts it when the master gets there
    if (paused != m_data.mediaIsPaused) {
        m_data.mediaIsPaused = paused;
        if (m_data.mpvInitialized) {
            mpv::qt::set_property_async(m_data.handle, QStringLiteral("pause"), m_data.mediaIsPaused);
            if (m_data.mediaIsPaused) {
                sgct::Log::Info("Media paused.");
                if (updateTime && !m_data.isStream)
                    mpv::qt::set_property_async(m_data.handle, QStringLiteral("time-pos"), m_data.timePos);
            }
            else {
                sgct::Log::Info("Media playing...");
            }
        }
    }
}

void MpvLayer::setTimePosition(double timePos, bool updateTime) {
    m_data.timePos = timePos;

    if (m_catchUp.active()) {
        updateCatchUp();
        if (m_catchUp.waiting())
            return;
    }
    if (updateTime && m_data.mpvInitialized)
        mpv::qt::set_property_async(m_data.handle, QStringLiteral("time-pos"), timePos);
}

std::optional<double> MpvLayer::leadOverMaster() {
    if (m_catchUp.active() || m_data.isStream || m_data.freeRunning || m_data.mediaIsPaused || m_masterPaused
        || m_data.playerSeeking || MpvLayer::loadProgress() != LoadProgress::Ready)
        return std::nullopt;
    const double lead = m_data.playerPosition - m_data.timePos;
    // More than this is no lead: one of the two has looped or sought already.
    return std::abs(lead) < 2. ? std::optional(lead) : std::nullopt;
}

void MpvLayer::updateCatchUp() {
    using Action = cplay::sync::CatchUp::Action;
    const auto setPaused = [this](bool paused) {
        m_data.mediaIsPaused = paused;
        mpv::qt::set_property_async(m_data.handle, QStringLiteral("pause"), paused);
    };
    const LoadProgress progress = MpvLayer::loadProgress();
    // No master time to catch up with, or nothing to play.
    if (m_data.freeRunning || m_data.isStream || progress == LoadProgress::Failed) {
        const bool release = m_catchUp.waiting();
        m_catchUp.cancel();
        m_data.heldPosition = -1.;
        if (release)
            setPaused(m_masterPaused);
        return;
    }
    if (progress != LoadProgress::Ready)
        return;

    cplay::sync::CatchUp::State state;
    state.master = m_masterPaused ? m_data.timePos : m_data.timePos + m_nodesLead;
    state.masterPaused = m_masterPaused;
    state.speed = m_data.playerSpeed;
    if (const double fps = m_data.playerFps; fps > 1.)
        state.frame = 1. / fps;
    state.end = m_data.loopTimeEnabled && m_data.loopTimeB > 0. ? m_data.loopTimeB : m_data.mediaDuration.load();
    // The position reads the target already while the seek runs.
    state.seeking = m_data.playerSeeking;
    state.position = m_data.playerPosition;

    const Action action = m_catchUp.step(state);
    m_data.heldPosition = m_catchUp.waiting() ? m_catchUp.target() : -1.;
    switch (action) {
    case Action::Seek:
        sgct::Log::Info(std::format("Catching up at {:.3f} s: waiting at {:.3f} s", state.master, m_catchUp.target()));
        if (!m_data.mediaIsPaused)
            setPaused(true);
        mpv::qt::set_property_async(m_data.handle, QStringLiteral("time-pos"), m_catchUp.target());
        break;
    case Action::Play:
        sgct::Log::Info(std::format("Playing with the other nodes at {:.3f} s, {:+.3f} s from the master",
                                    state.master, m_nodesLead));
        setPaused(false);
        break;
    default:
        break;
    }
}

bool MpvLayer::seekSettledAt(double target) {
    if (!m_data.mpvInitialized || !m_data.handle || m_data.loadFailed || m_data.isStream || !m_data.hasVideo)
        return true;
    {
        const std::lock_guard<std::mutex> lock(m_data.loadStatusMutex);
        if (!m_data.fileLoaded || m_data.loadedFile.empty())
            return true; // nothing to seek; loads are waited for on their own
    }
    // While a seek runs, the position already reads the target: wait until it is done.
    if (m_data.playerSeeking || !m_data.playerHasPosition)
        return false;
    // A target past the end (a shorter file on this node) stops at the last frame.
    if (const double duration = m_data.mediaDuration; duration > 0.0)
        target = std::min(target, duration);
    return std::abs(m_data.playerPosition - target) <= kSeekSettledTolerance;
}

void MpvLayer::setLoopTime(double A, double B, bool enabled) {
    m_data.loopTimeEnabled = enabled;
    m_data.loopTimeA = A;
    m_data.loopTimeB = B;

    if (m_data.mpvInitialized) {
        if (enabled && m_data.eofMode == 2) {
            mpv::qt::set_property_async(m_data.handle, QStringLiteral("ab-loop-a"), A);
            mpv::qt::set_property_async(m_data.handle, QStringLiteral("ab-loop-b"), B);
        }
        else {
            mpv::qt::set_property_async(m_data.handle, QStringLiteral("ab-loop-a"), QStringLiteral("no"));
            mpv::qt::set_property_async(m_data.handle, QStringLiteral("ab-loop-b"), QStringLiteral("no"));
        }
    }

    if (isMaster())
        setNeedSync();
}

bool MpvLayer::loopTimeEnabled() const {
    return m_data.loopTimeEnabled;
}

double MpvLayer::loopTimeA() const {
    return m_data.loopTimeA;
}

double MpvLayer::loopTimeB() const {
    return m_data.loopTimeB;
}

void MpvLayer::setValue(std::string param, int val) {
    if (m_data.mpvInitialized) {
        mpv::qt::set_property_async(m_data.handle, QString::fromStdString(param), val);
    }
}

void MpvLayer::setSpeed(double speed) {
    if (m_data.mpvInitialized) {
        mpv::qt::set_property_async(m_data.handle, QStringLiteral("speed"), speed);
    }
}

double MpvLayer::speed() {
    return m_data.playerSpeed;
}

void MpvLayer::updateFrameSyncSettings() {
    // Frame sync tunables are mirrored from the master into SyncVariables
    // (see MpvObject::updateFrameSyncSettings), so slaves read the synced values.
    const SyncHelper::SyncVariables& v = SyncHelper::instance().variables;
    m_frameSyncController.configure(
        v.frameSyncSeekThreshold,
        v.frameSyncSpeedAdjustThreshold,
        v.frameSyncMaxSpeedAdjust,
        v.frameSyncInitialOffset);
}

void MpvLayer::applyFrameSyncCorrection(double masterPos, double slavePos, double baseSpeed) {
    using namespace std::chrono;
    const auto now = steady_clock::now();
    constexpr auto settleTime = milliseconds(1000);

    if (m_frameSyncSeekPending) {
        if (std::abs(slavePos - m_frameSyncSeekTarget) >= 0.5 && now - m_frameSyncSeekTime < seconds(3)) {
            return;
        }
        m_frameSyncSeekPending = false;
        m_frameSyncNeedsSettle = true;
    }

    // First valid position after load/unpause/seek: let playback get going before judging drift.
    if (m_frameSyncNeedsSettle) {
        m_frameSyncNeedsSettle = false;
        m_frameSyncHoldUntil = now + settleTime;
    }
    if (now < m_frameSyncHoldUntil) {
        return;
    }

    const double interval = SyncHelper::instance().variables.frameSyncSyncInterval;
    if (now - m_frameSyncLastCheck < std::chrono::duration<double>(interval)) {
        return;
    }
    m_frameSyncLastCheck = now;

    FrameSyncController::Decision d = m_frameSyncController.decide(masterPos, slavePos, baseSpeed);
    switch (d.action) {
    case FrameSyncController::Action::None:
        if (baseSpeed != speed()) {
            setSpeed(baseSpeed);
        }
        break;
    case FrameSyncController::Action::SpeedAdjust:
        setSpeed(d.speed);
        break;
    case FrameSyncController::Action::HardSeek:
        frameSyncSeek(d.seekTarget, baseSpeed);
        break;
    }
}

void MpvLayer::frameSyncSeek(double target, double baseSpeed) {
    if (baseSpeed != speed()) {
        setSpeed(baseSpeed);
    }
    setTimePosition(target, true);
    m_frameSyncSeekPending = true;
    m_frameSyncSeekTarget = target;
    m_frameSyncSeekTime = std::chrono::steady_clock::now();
}

void MpvLayer::setAudioFile(const std::string &audioFile) {
    m_data.audioFile = audioFile;
}

void MpvLayer::setAudioFiles(const std::vector<std::string> &audioFiles) {
    const std::lock_guard<std::mutex> lock(m_data.audioSelectMutex);
    m_data.audioFiles = audioFiles;
}

void MpvLayer::setVideoDisabled(bool disabled) {
    m_data.videoDisabled = disabled;
}

void MpvLayer::setAudioTrackByFile(bool enabled, const std::string &fileName) {
    {
        const std::lock_guard<std::mutex> lock(m_data.audioSelectMutex);
        if (m_data.selectAudioByFile == enabled && m_data.audioTrackFile == fileName)
            return;
        m_data.selectAudioByFile = enabled;
        m_data.audioTrackFile = fileName;
    }
    if (m_data.audioEnabled && m_data.handle && m_data.mpvInitialized && hasLoadedFile(m_data))
        loadAudioId(m_data);
}

std::string MpvLayer::mpvOptionsName() const {
    return m_data.mpvOptionsName;
}

void MpvLayer::setMpvOptionsName(const std::string &name) {
    if (!m_data.mpvOptionsName.change(name))
        return;

    // The selection changed, so the currently loaded configuration is stale.
    m_data.mpvOptionsApplied = false;

    applyMpvOptions();

    if (isMaster())
        setNeedSync();
}

void MpvLayer::applyMpvOptions() {
    if (!m_data.mpvInitialized)
        return;

    // Only push configuration to mpv when it has not been applied yet for the
    // current options identifier. This keeps repeated sync updates cheap.
    if (m_data.mpvOptionsApplied && m_data.mpvOptionsNameApplied == m_data.mpvOptionsName.get())
        return;

    // Re-apply global settings first, then the layer-specific options
    loadGlobalConfigurations(m_data.handle, isMaster(), m_data.loggingOn);

    std::string optionsPath = mpvOptionsFilePath(m_data);
    if (!optionsPath.empty()) {
        mpv::qt::load_configurations(m_data.handle, QString::fromStdString(optionsPath), m_data.loggingOn);
    }
    if (m_data.decodeOnCpuOnly)
        mpv::qt::set_property(m_data.handle, QStringLiteral("hwdec"), QStringLiteral("no"), m_data.loggingOn);

    m_data.mpvOptionsNameApplied = m_data.mpvOptionsName;
    m_data.mpvOptionsApplied = true;
    updateAudioRelay(true);
}

void MpvLayer::reportSwap() {
    if (m_data.renderContext) {
        mpv_render_context_report_swap(m_data.renderContext);
    }
}
