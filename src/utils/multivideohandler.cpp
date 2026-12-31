/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "multivideohandler.h"
#include <layers/layergraveyard.h>
#include <layers/videolayer.h>
#include <layers/audiolayer.h>
#ifdef VULKAN_ENGINE_SUPPORT
#include <layers/vulkanvideolayer.h>
#endif
#include "locationsettings.h"
#include "pathutils.h"
#include <sgct/sgct.h>

#include <QDir>
#include <QFileInfo>

// Resolve a potentially relative file path against known search locations.
static std::string resolveFilePath(const std::string& filePath) {
    // In practice, users should use absolute paths or paths relative to CWD.
    const QStringList searchPaths = {QDir::currentPath(), LocationSettings::cPlayFileLocation(),
                                     LocationSettings::cPlayMediaLocation(), LocationSettings::univiewVideoLocation()};
    const QString found = PathUtils::checkAndCorrectPath(QString::fromStdString(filePath), searchPaths);

    // Return original path if not found — let mpv handle the error
    return found.isEmpty() ? filePath : found.toStdString();
}


MultiVideoHandler::MultiVideoHandler() {}

MultiVideoHandler::~MultiVideoHandler() {
    clearAll();
}

void MultiVideoHandler::setConfig(const MultiVideoConfig& config,
                                   const std::string& nodeId,
                                   BaseLayer::gl_adress_func_v1 opa,
                                   bool allowDirectRendering,
                                   bool loggingOn,
                                   const std::string& logLevel) {
    clearAll();

    if (!config.isValid()) {
        sgct::Log::Warning("MultiVideoHandler: config has no valid entries, no sub-layers created");
        return;
    }

    // Get master parameters to use as defaults for all sub-players
    const auto& masterParams = config.masterParams();

    const auto& entries = config.entries();
    for (const auto& entry : entries) {
        std::string filePath = MultiVideoConfig::resolvePathForNode(entry, nodeId);

        // Resolve relative paths against known locations (PathUtils::checkAndCorrectPath)
        if (!filePath.empty()) {
            filePath = resolveFilePath(filePath);
        }

        if (filePath.empty()) {
            // Audio-only entries are commonly targeted at a single node (the one wired to
            // the sound system), so other nodes having no file for them is expected.
            if (entry.audioOnly) {
                sgct::Log::Info(std::format(
                    "MultiVideoHandler: audio entry '{}' is not assigned to node '{}'",
                    entry.name, nodeId));
            } else {
                sgct::Log::Warning(std::format(
                    "MultiVideoHandler: no path resolved for entry '{}' on node '{}', skipping",
                    entry.name, nodeId));
            }
            continue;
        }

        if (entry.audioOnly) {
            // Audio-only sub-player: no video decoding and no texture, so the renderer skips it.
            auto audioSub = std::make_shared<AudioLayer>(opa, allowDirectRendering, loggingOn, logLevel);
            audioSub->setIsMaster(false);
            audioSub->enableAudio(true);
            audioSub->setShouldUpdate(true);
            audioSub->initializeAndLoad(filePath);

            sgct::Log::Info(std::format(
                "MultiVideoHandler: created audio sub-layer '{}' -> '{}'", entry.name, filePath));

            m_subLayers.push_back(audioSub);
            continue;
        }

#ifdef VULKAN_ENGINE_SUPPORT
        // Per-node files in ProRes/ProRes RAW/APV play on the Vulkan engine, others on mpv.
        auto sub = std::make_shared<VulkanVideoLayer>(opa, allowDirectRendering, loggingOn, logLevel);
#else
        auto sub = std::make_shared<VideoLayer>(opa, allowDirectRendering, loggingOn, logLevel);
#endif
        sub->setIsMaster(false);

        // Apply master parameters as base defaults first (if master file is specified)
        if (!masterParams.file.empty()) {
            sub->setGridMode(masterParams.gridMode);
            sub->setStereoMode(masterParams.stereoMode);
            sub->enableAudio(masterParams.audio);
        }

        // Then override with per-entry values from JSON (per-entry always takes precedence)
        sub->setGridMode(entry.gridMode);
        sub->setStereoMode(entry.stereoMode);
        sub->setEyeMode(entry.eyeMode);

        if (entry.gridMode == static_cast<uint8_t>(BaseLayer::GridMode::Plane)) {
            sub->setPlaneElevation(entry.planeElevation);
            sub->setPlaneAzimuth(entry.planeAzimuth);
            sub->setPlaneRoll(entry.planeRoll);
            sub->setPlaneDistance(entry.planeDistance);
            sub->setPlaneSize(glm::vec2(static_cast<float>(entry.planeWidth),
                                         static_cast<float>(entry.planeHeight)),
                              entry.planeAspectRatioConsideration);
        } else {
            sub->setRotate(entry.rotate);
            sub->setTranslate(entry.translate);
            if (entry.fisheyeCropEnabled) {
                BaseLayer::FisheyeCrop crop;
                crop.enabled = true;
                crop.fov = entry.fisheyeFov;
                crop.orientation = entry.fisheyeOrientation;
                crop.crop = entry.fisheyeCrop;
                sub->setFisheyeCrop(crop);
            }
        }

        if (entry.roiEnabled) {
            sub->setRoiEnabled(entry.roiEnabled);
            sub->setRoi(entry.roi);
        }

        // Audio is resolved per node: a per-node override in "paths" wins over the entry default.
        const bool audioOn = MultiVideoConfig::audioEnabledForNode(entry, nodeId);
        sub->enableAudio(audioOn);
        sub->setAlpha(1.f);
        sub->setShouldUpdate(true);

        // Apply optional separate audio file via setAudioFile() before loading.
        // This passes the audio-file parameter to mpv's loadfile command,
        // consistent with how MpvObject::loadItem handles it for cplayfiles.
        const std::string audioFile = MultiVideoConfig::audioFileForNode(entry, nodeId);
        if (audioOn && !audioFile.empty()) {
            sub->setAudioFile(resolveFilePath(audioFile));
        }

        // Initialize and load the file
        sub->initializeAndLoad(filePath);

        sgct::Log::Info(std::format(
            "MultiVideoHandler: created sub-layer '{}' -> '{}' (audio {})",
            entry.name, filePath, audioOn ? "on" : "off"));

        m_subLayers.push_back(sub);
    }

    m_active = !m_subLayers.empty();
    sgct::Log::Info(std::format("MultiVideoHandler: {} sub-layers active", m_subLayers.size()));
}

bool MultiVideoHandler::isActive() const {
    return m_active;
}

bool MultiVideoHandler::hasSubLayers() const {
    return m_active && !m_subLayers.empty();
}

std::vector<std::shared_ptr<BaseLayer>>& MultiVideoHandler::subLayers() const {
    return m_subLayers;
}

void MultiVideoHandler::updateSubLayers() {
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->updateFrame();
        }
    }
}

void MultiVideoHandler::applyTime(double pos, bool dirty, bool masterHasAudio) {
    for (auto& sub : m_subLayers) {
        if (auto* player = dynamic_cast<MpvLayer*>(sub.get()))
            player->setMasterHasAudio(masterHasAudio);
        if (sub)
            sub->setTimePosition(pos, dirty);
    }
}

void MultiVideoHandler::applyPause(bool paused) {
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->setTimePause(paused, false);
        }
    }
}

void MultiVideoHandler::applyEofMode(int eofMode) {
    // Forward the master's eofMode to every sub-player so they share the same
    // end-of-file behaviour (pause/continue/loop). This is required for looping:
    // the loop-boundary time re-sync in MpvLayer only triggers
    // when the sub-player's eofMode > 1, and ab-loop is only applied when
    // eofMode == 2. Without this, sub-players kept their default eofMode (-1)
    // and drifted out of sync with the master after each loop.
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->setEOFMode(eofMode);
        }
    }
}

void MultiVideoHandler::applyLoopTime(double A, double B, bool enabled) {
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->setLoopTime(A, B, enabled);
        }
    }
}

void MultiVideoHandler::applyValue(const std::string& param, int val) {
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->setValue(param, val);
        }
    }
}

void MultiVideoHandler::applySpeed(double speed) {
    for (const auto& sub : m_subLayers) {
        if (auto* player = dynamic_cast<MpvLayer*>(sub.get()))
            player->setSpeed(speed);
    }
}

void MultiVideoHandler::applyVolume(int volume) {
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->setVolume(volume);
        }
    }
}

void MultiVideoHandler::applyMute(bool mute) {
    // Sub-players without audio ignore this (MpvLayer only mutes when its audio is enabled).
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->setVolumeMute(mute);
        }
    }
}

void MultiVideoHandler::clearAll() {
    for (auto& sub : m_subLayers) {
        if (sub) {
            sub->stop();
            LayerGraveyard::buryStopped(sub); // drawing does not wait until the player is closed
        }
    }
    m_subLayers.clear();
    m_active = false;
}
