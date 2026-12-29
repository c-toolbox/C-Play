/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "httpserverthread.h"
#include "utils/controlnumbers.h"
#include <cmath>
#include "mpvobject.h"
#include "playbacksettings.h"
#include "playercontroller.h"
#include "slidesmodel.h"
#include "layersmodel.h"
#include "layers/baselayer.h"
#include "controleventfeed.h"
#include "tcp/tcpcontrolrestapi.h"
#ifdef WEB_VIEWS_SUPPORT
#include "layerviewcontroller.h"
#include "utils/domepointer.h"
#include "moviecontroller.h"
#include "presentercontroller.h"
#include "utils/seekpreview.h"
#endif
#ifdef MOVIE_PREVIEW_SUPPORT
#include "webrtc/moviepreviewstreamer.h"
#endif

#include <QColor>
#include <QFile>
#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkInterface>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <optional>

#pragma warning(disable : 4996)

using ControlNumbers::stringToDouble;
using ControlNumbers::stringToInt;

static void badRequest(httplib::Response &response, const std::string &message) {
    response.status = 400;
    response.set_content(message, "text/plain");
}

std::string formatTime(double timeInSeconds, std::string format = "hh:mm:ss/zz") {
    QTime t(0, 0, 0);
    QString formatQ = QString::fromStdString(format);
    QString formattedTime = t.addMSecs(static_cast<qint64>(timeInSeconds * 1000)).toString(formatQ);
    return formattedTime.toStdString();
}

// Runs fn on the thread of context and waits up to timeoutMs for its result, nullopt on timeout.
// Unlike a BlockingQueuedConnection it cannot dead-lock while the GUI thread waits for the server
// to stop, and it stops waiting once stopping is set. Runs fn directly when already on that thread
// (control actions dispatched from TCP).
template <typename T>
std::optional<T> runOnThreadOf(QObject *context, std::function<T()> fn, int timeoutMs = 5000, const std::atomic_bool *stopping = nullptr) {
    if (!context)
        return std::nullopt;
    if (QThread::currentThread() == context->thread())
        return fn();
    auto promise = std::make_shared<std::promise<T>>();
    auto future = promise->get_future();
    QMetaObject::invokeMethod(context, [promise, fn = std::move(fn)]() { promise->set_value(fn()); }, Qt::QueuedConnection);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready) {
        if ((stopping && stopping->load()) || std::chrono::steady_clock::now() >= deadline)
            return std::nullopt;
    }
    return future.get();
}

HttpServerThread::HttpServerThread(QObject *parent)
    : QThread(parent),
        m_mpv(nullptr),
        m_slidesModel(nullptr),
        runServer(false),
        portServer(7007) {
}

HttpServerThread::~HttpServerThread() {
    terminate();
    wait();
}

void HttpServerThread::setupHttpServer() {
    QFile httpServerConfFile(QStringLiteral("./data/http-server-conf.json"));

    QJsonObject httpServerConf;
    if (httpServerConfFile.open(QIODevice::ReadOnly))
        httpServerConf = QJsonDocument::fromJson(httpServerConfFile.readAll()).object();
    runServer = httpServerConf.value(QStringLiteral("run")).toString() == QStringLiteral("yes");
    portServer = httpServerConf.value(QStringLiteral("port")).toInt(7007);
    // Replies are UTF-8 (titles, names and paths can hold characters such as å, ä and ö).
    // Without a charset, browsers and other clients may read text/plain in another encoding.
    svr.set_post_routing_handler([](const httplib::Request &, httplib::Response &res) {
        const std::string type = res.get_header_value("Content-Type");
        if ((type.starts_with("text/") || type.starts_with("application/json") || type.starts_with("application/javascript"))
            && type.find("charset") == std::string::npos) {
            res.headers.erase("Content-Type");
            res.set_header("Content-Type", type + "; charset=utf-8");
        }
    });
    // Register actions even when the HTTP listener is disabled. TCP dispatch uses
    // these same callbacks on the player thread, without a loopback HTTP request.
    {
        registerTcpControlRoutes(svr, m_tcpControlManager,
            [this](const std::string &path, httplib::Server::Handler handler) { registerPost(path, std::move(handler)); });
        svr.Get("/event_topics", [](const httplib::Request &, httplib::Response &res) {
            res.set_content(QJsonDocument(QJsonArray::fromStringList(ControlEventFeed::availableTopics()))
                .toJson(QJsonDocument::Compact).toStdString(), "application/json");
        });
        const auto requestTopics = [](const httplib::Request &req) {
            return req.has_param("topics") ? QString::fromStdString(req.get_param_value("topics")).split(QLatin1Char(','))
                : QStringList{QStringLiteral("*")};
        };
        svr.Get("/events", [this, requestTopics](const httplib::Request &req, httplib::Response &res) {
            const auto topics = requestTopics(req);
            const QString since = QString::fromStdString(req.get_param_value("since"));
            bool cursorValid = true, waitValid = true;
            if (!since.isEmpty()) since.toULongLong(&cursorValid);
            const int wait = req.has_param("wait") ? QString::fromStdString(req.get_param_value("wait")).toInt(&waitValid) : 0;
            if (!ControlEventFeed::validateTopics(topics) || !cursorValid || !waitValid || wait < 0 || wait > 25000) {
                res.status = 400;
                res.set_content("Invalid topics, since cursor or wait (0-25000 ms)", "text/plain");
                return;
            }
            if (!m_eventFeed) { res.status = 503; return; }
            res.set_header("Cache-Control", "no-store");
            res.set_content(QJsonDocument(m_eventFeed->read(topics, since, wait))
                .toJson(QJsonDocument::Compact).toStdString(), "application/json");
        });
        if (runServer && m_eventFeed && httpServerConf.contains(QStringLiteral("websocketPort"))) {
            const int port = httpServerConf.value(QStringLiteral("websocketPort")).toInt();
            if (port > 0 && port <= 65535) m_eventFeed->setWebSocketPort(static_cast<quint16>(port));
            else qWarning("Invalid event websocketPort (must be 1-65535)");
        }
        svr.Get("/status", [](const httplib::Request &, httplib::Response &res) {
            res.set_content("OK", "text/plain");
        });
        registerPost("/status", [](const httplib::Request &, httplib::Response &res) {
            res.set_content("OK", "text/plain");
        });

        registerPost("/quit", [this](const httplib::Request&, httplib::Response& res) {
            res.set_content("Quitting C-Play", "text/plain");
            Q_EMIT quitCPlay();
        });

        registerPost("/play", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT playMedia();
            res.set_content("Play", "text/plain");
        });

        registerPost("/pause", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT pauseMedia();
            res.set_content("Pause", "text/plain");
        });

        registerPost("/stop", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT rewindMedia();
            res.set_content("Stop/rewind", "text/plain");
        });

        registerPost("/rewind", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT rewindMedia();
            res.set_content("Stop/rewind", "text/plain");
        });

        auto positionGetHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            if (m_mpv) {
                if (req.has_param("format")) {
                    res.set_content(formatTime(m_mpv->position(), req.get_param_value("format")), "text/plain");
                } else {
                    res.set_content(std::to_string(m_mpv->position()), "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/position", positionGetHandler);
        registerPost("/position", [this, positionGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("set")) {
                double value = 0;
                if (!stringToDouble(req.get_param_value("set"), value) || value < 0)
                    return badRequest(res, "Expected non-negative seconds");
                Q_EMIT setPosition(value);
            }
            positionGetHandler(req, res);
        });

        registerPost("/seek", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("time")) {
                int timeInSec = 0;
                if (stringToInt(req.get_param_value("time"), timeInSec)) {
                    // Read before the seek, which can already have moved the position afterwards.
                    const auto position = runOnThreadOf<double>(this, [this]() { return m_mpv ? m_mpv->position() : -1.0; }, 5000, &m_stopping);
                    if (!position) {
                        res.status = 503;
                        res.set_content("C-Play did not respond", "text/plain");
                        return;
                    }
                    Q_EMIT seekInMedia(timeInSec);
                    if (*position >= 0) {
                        if (req.has_param("format")) {
                            res.set_content(formatTime(*position + timeInSec, req.get_param_value("format")), "text/plain");
                        } else {
                            res.set_content(std::to_string(*position + timeInSec), "text/plain");
                        }
                    } else {
                        res.set_content("Seeking " + req.get_param_value("time") + " s", "text/plain");
                    }
                } else {
                    badRequest(res, "Supply parameter time with a positive or negative value (in seconds)");
                }
            } else {
                badRequest(res, "Supply parameter time with a positive or negative value (in seconds)");
            }
        });

        auto remainingHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            if (m_mpv) {
                if (req.has_param("format")) {
                    res.set_content(formatTime(m_mpv->remaining(), req.get_param_value("format")), "text/plain");
                } else {
                    res.set_content(std::to_string(m_mpv->remaining()), "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/remaining", remainingHandler);
        registerPost("/remaining", remainingHandler);

        auto durationHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            if (m_mpv) {
                if (req.has_param("format")) {
                    res.set_content(formatTime(m_mpv->duration(), req.get_param_value("format")), "text/plain");
                } else {
                    res.set_content(std::to_string(m_mpv->duration()), "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/duration", durationHandler);
        registerPost("/duration", durationHandler);

        auto autoPlayGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                if (m_mpv->autoPlay()) {
                    res.set_content("1", "text/plain");
                } else {
                    res.set_content("0", "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/auto_play", autoPlayGetHandler);
        registerPost("/auto_play", [this, autoPlayGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int value = -1;
                if (stringToInt(req.get_param_value("on"), value)) {
                    if (value == 1) {
                        Q_EMIT setAutoPlay(true);
                        res.set_content("Auto-play is On", "text/plain");
                    } else if (value == 0) {
                        Q_EMIT setAutoPlay(false);
                        res.set_content("Auto-play is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                autoPlayGetHandler(req, res);
            }
        });

        auto speedGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->speed()), "text/plain");
            } else {
                res.set_content("1", "text/plain");
            }
        });
        svr.Get("/speed", speedGetHandler);
        registerPost("/speed", [this, speedGetHandler](const httplib::Request& req, httplib::Response& res) {
            if (req.has_param("factor")) {
                double value = 0;
                if (!stringToDouble(req.get_param_value("factor"), value) || value < 0.01 || value > 100)
                    return badRequest(res, "Expected speed factor from 0.01 to 100");
                Q_EMIT setSpeed(value);
            }
            speedGetHandler(req, res);
        });

        auto volumeGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->volume()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/volume", volumeGetHandler);
        registerPost("/volume", [this, volumeGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("level")) {
                int value = 0;
                if (!stringToInt(req.get_param_value("level"), value) || value < 0 || value > 100)
                    return badRequest(res, "Expected volume level from 0 to 100");
                Q_EMIT setVolume(value);
            }
            volumeGetHandler(req, res);
        });

        auto fadeDurationHandler = onPlayerThread([](const httplib::Request &req, httplib::Response &res) {
            double fadeDurationTime = double(PlaybackSettings::fadeDuration()) / 1000.0;
            if (req.has_param("format")) {
                res.set_content(formatTime(fadeDurationTime, req.get_param_value("format")), "text/plain");
            } else {
                res.set_content(std::to_string(fadeDurationTime), "text/plain");
            }
        });
        svr.Get("/fade_duration", fadeDurationHandler);
        registerPost("/fade_duration", fadeDurationHandler);

        registerPost("/fade_volume_down", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT fadeVolumeDown();
            res.set_content("Fading volume down", "text/plain");
        });

        registerPost("/fade_volume_up", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT fadeVolumeUp();
            res.set_content("Fading volume up", "text/plain");
        });

        registerPost("/fade_image_down", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT fadeImageDown();
            res.set_content("Fading image down", "text/plain");
        });

        registerPost("/fade_image_up", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT fadeImageUp();
            res.set_content("Fading image up", "text/plain");
        });

        auto syncImageVolumeFadeGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->syncVolumeVisibilityFading()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/sync_image_volume_fade", syncImageVolumeFadeGetHandler);
        registerPost("/sync_image_volume_fade", [this, syncImageVolumeFadeGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("value")) {
                std::string valueStr = req.get_param_value("value");
                int value = 0;
                if (!stringToInt(valueStr, value) || (value != 0 && value != 1))
                    return badRequest(res, "Expected sync value 0 or 1");
                Q_EMIT setSyncVolumeVisibilityFading(value == 1);
                res.set_content("Setting syncImageVolumeFade to " + valueStr, "text/plain");
            } else {
                syncImageVolumeFadeGetHandler(req, res);
            }
        });

        auto visibilityHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->visibility()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/visibility", visibilityHandler);
        registerPost("/visibility", visibilityHandler);

        auto stereoModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->stereoscopicMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/stereo_mode", stereoModeHandler);
        registerPost("/stereo_mode", stereoModeHandler);

        auto gridModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->gridToMapOn()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/grid_mode", gridModeHandler);
        registerPost("/grid_mode", gridModeHandler);

        auto backgroundImageGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                if (playctrl->backgroundVisibility() == 0.f) {
                    res.set_content("0", "text/plain");
                } else {
                    res.set_content("1", "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/background_image", backgroundImageGetHandler);
        registerPost("/background_image", [this, backgroundImageGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int value = -1;
                if (stringToInt(req.get_param_value("on"), value)) {
                    if (value == 1) {
                        Q_EMIT setBackgroundVisibility(1.f);
                        res.set_content("Background image is On", "text/plain");
                    } else if (value == 0) {
                        Q_EMIT setBackgroundVisibility(0.f);
                        res.set_content("Background image is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                backgroundImageGetHandler(req, res);
            }
        });

        auto backgroundModeGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(std::to_string(playctrl->backgroundMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/background_mode", backgroundModeGetHandler);
        registerPost("/background_mode", [this, backgroundModeGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("mode")) {
                const std::string mode = req.get_param_value("mode");
                if (mode == "0" || mode == "image") {
                    Q_EMIT setBackgroundMode(0);
                    res.set_content("Background mode is image", "text/plain");
                } else if (mode == "1" || mode == "color") {
                    Q_EMIT setBackgroundMode(1);
                    res.set_content("Background mode is color", "text/plain");
                } else {
                    badRequest(res, "Supply parameter mode with value 0 (image) or 1 (color)");
                }
            } else {
                backgroundModeGetHandler(req, res);
            }
        });

        auto backgroundColorGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(playctrl->backgroundColor().toStdString(), "text/plain");
            } else {
                res.set_content("#000000", "text/plain");
            }
        });
        svr.Get("/background_color", backgroundColorGetHandler);
        registerPost("/background_color", [this, backgroundColorGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("color")) {
                // Accepts RRGGBB (as '#' must be URL encoded as %23), #RRGGBB or a color name
                const QString color = QString::fromStdString(req.get_param_value("color"));
                QColor c(color);
                if (!c.isValid())
                    c = QColor(QLatin1Char('#') + color);
                if (c.isValid()) {
                    const QString hex = c.name(QColor::HexRgb);
                    Q_EMIT setBackgroundColor(hex);
                    res.set_content("Background color is " + hex.toStdString(), "text/plain");
                } else {
                    badRequest(res, "Supply parameter color as RRGGBB, e.g. color=1a2b3c");
                }
            } else {
                backgroundColorGetHandler(req, res);
            }
        });

        auto backgroundImageStereoModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(std::to_string(playctrl->backgroundStereoMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/background_image_stereo_mode", backgroundImageStereoModeHandler);
        registerPost("/background_image_stereo_mode", backgroundImageStereoModeHandler);

        auto backgroundImageGridModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(std::to_string(playctrl->backgroundGridMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/background_image_grid_mode", backgroundImageGridModeHandler);
        registerPost("/background_image_grid_mode", backgroundImageGridModeHandler);

        auto foregroundImageGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                if (playctrl->foregroundVisibility() == 0.f) {
                    res.set_content("0", "text/plain");
                } else {
                    res.set_content("1", "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/foreground_image", foregroundImageGetHandler);
        registerPost("/foreground_image", [this, foregroundImageGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int value = -1;
                if (stringToInt(req.get_param_value("on"), value)) {
                    if (value == 1) {
                        Q_EMIT setForegroundVisibility(1.f);
                        res.set_content("Foreground image is On", "text/plain");
                    } else if (value == 0) {
                        Q_EMIT setForegroundVisibility(0.f);
                        res.set_content("Foreground image is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                foregroundImageGetHandler(req, res);
            }
        });

        auto foregroundImageStereoModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(std::to_string(playctrl->foregroundStereoMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/foreground_image_stereo_mode", foregroundImageStereoModeHandler);
        registerPost("/foreground_image_stereo_mode", foregroundImageStereoModeHandler);

        auto foregroundImageGridModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(std::to_string(playctrl->foregroundGridMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/foreground_image_grid_mode", foregroundImageGridModeHandler);
        registerPost("/foreground_image_grid_mode", foregroundImageGridModeHandler);

        auto eofModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->eofMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/eof_mode", eofModeHandler);
        registerPost("/eof_mode", eofModeHandler);

        auto loopModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->eofMode()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/loop_mode", loopModeHandler);
        registerPost("/loop_mode", loopModeHandler);

        auto viewModeGetHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            PlayerController *playctrl = qobject_cast<PlayerController *>(parent());
            if (playctrl) {
                res.set_content(std::to_string(playctrl->getViewModeOnClients()), "text/plain");
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/view_mode", viewModeGetHandler);
        registerPost("/view_mode", [this, viewModeGetHandler](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("mode")) {
                int value = 0;
                if (!stringToInt(req.get_param_value("mode"), value) || value < 0 || value > 1)
                    return badRequest(res, "Expected view mode 0 or 1");
                Q_EMIT setViewMode(value);
            }
            viewModeGetHandler(req, res);
        });

        auto mediaTitleHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                res.set_content(m_mpv->mediaTitle().toStdString(), "text/plain");
            } else {
                res.set_content("", "text/plain");
            }
        });
        svr.Get("/media_title", mediaTitleHandler);
        registerPost("/media_title", mediaTitleHandler);

        auto audiotracksHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            std::string charsPerItem = "";
            std::string removeLoadedFilePrefix = "";
            if (req.has_param("charsPerItem")) {
                charsPerItem = req.get_param_value("charsPerItem");
            }
            if (req.has_param("removeLoadedFilePrefix")) {
                removeLoadedFilePrefix = req.get_param_value("removeLoadedFilePrefix");
            }
            res.set_content(getAudioTracksItems(charsPerItem, removeLoadedFilePrefix), "text/plain");
        });
        svr.Get("/audiotracks", audiotracksHandler);
        registerPost("/audiotracks", audiotracksHandler);

        auto playingInAudiotracksHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            res.set_content(getPlaylingItemIndexFromAudioTracks(), "text/plain");
        });
        svr.Get("/playing_in_audiotracks", playingInAudiotracksHandler);
        registerPost("/playing_in_audiotracks", playingInAudiotracksHandler);

        registerPost("/load_from_audiotracks", [this](const httplib::Request &req, httplib::Response &res) {
            int index = -1;
            if (!readIndex(req, res, 0, [this]() { return m_mpv && m_mpv->audioTracksModel() ? m_mpv->audioTracksModel()->countTracks() : 0; }, index))
                return;
            Q_EMIT loadFromAudioTracks(index);
            res.set_content("Loading audio track with index: " + std::to_string(index), "text/plain");
        });

        auto playlistHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            std::string charsPerItem = "";
            if (req.has_param("charsPerItem")) {
                charsPerItem = req.get_param_value("charsPerItem");
            }
            res.set_content(getPlayListItems(charsPerItem), "text/plain");
        });
        svr.Get("/playlist", playlistHandler);
        registerPost("/playlist", playlistHandler);

        auto playingInPlaylistHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            res.set_content(getPlaylingItemIndexFromPlaylist(), "text/plain");
        });
        svr.Get("/playing_in_playlist", playingInPlaylistHandler);
        registerPost("/playing_in_playlist", playingInPlaylistHandler);

        registerPost("/load_from_playlist", [this](const httplib::Request &req, httplib::Response &res) {
            int index = -1;
            if (!readIndex(req, res, 0, [this]() { return m_mpv && m_mpv->getPlayListModel() ? m_mpv->getPlayListModel()->getPlayListSize() : 0; }, index))
                return;
            Q_EMIT loadFromPlaylist(index);
            res.set_content("Loading media with index: " + std::to_string(index), "text/plain");
        });

        auto sectionsHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            std::string charsPerItem = "";
            if (req.has_param("charsPerItem")) {
                charsPerItem = req.get_param_value("charsPerItem");
            }
            res.set_content(getSectionsItems(charsPerItem), "text/plain");
        });
        svr.Get("/sections", sectionsHandler);
        registerPost("/sections", sectionsHandler);

        auto playingInSectionsHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            res.set_content(getPlaylingItemIndexFromSections(), "text/plain");
        });
        svr.Get("/playing_in_sections", playingInSectionsHandler);
        registerPost("/playing_in_sections", playingInSectionsHandler);

        registerPost("/load_from_sections", [this](const httplib::Request &req, httplib::Response &res) {
            int index = -1;
            if (!readIndex(req, res, -1, [this]() { return m_mpv && m_mpv->getPlaySectionsModel() ? m_mpv->getPlaySectionsModel()->getNumberOfSections() : 0; }, index))
                return;
            Q_EMIT loadFromSections(index);
            res.set_content("Loading section with index: " + std::to_string(index), "text/plain");
        });

        auto sectionStartTimeHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            if (m_mpv) {
                int playingIndex = m_mpv->getPlaySectionsModel()->getPlayingSection();
                if (playingIndex >= 0) {
                    double startTime = m_mpv->getPlaySectionsModel()->sectionStartTime(playingIndex);
                    if (req.has_param("format")) {
                        res.set_content(formatTime(startTime, req.get_param_value("format")), "text/plain");
                    } else {
                        res.set_content(std::to_string(startTime), "text/plain");
                    }
                } else {
                    res.set_content("0", "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/section_start_time", sectionStartTimeHandler);
        registerPost("/section_start_time", sectionStartTimeHandler);

        auto sectionEndTimeHandler = onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            if (m_mpv) {
                int playingIndex = m_mpv->getPlaySectionsModel()->getPlayingSection();
                if (playingIndex >= 0) {
                    double endTime = m_mpv->getPlaySectionsModel()->sectionEndTime(playingIndex);
                    if (req.has_param("format")) {
                        res.set_content(formatTime(endTime, req.get_param_value("format")), "text/plain");
                    } else {
                        res.set_content(std::to_string(endTime), "text/plain");
                    }
                } else {
                    res.set_content("0", "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/section_end_time", sectionEndTimeHandler);
        registerPost("/section_end_time", sectionEndTimeHandler);

        auto sectionEndModeHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                int playingIndex = m_mpv->getPlaySectionsModel()->getPlayingSection();
                if (playingIndex >= 0) {
                    int endMode = m_mpv->getPlaySectionsModel()->sectionEOSMode(playingIndex);
                    res.set_content(std::to_string(endMode), "text/plain");
                } else {
                    res.set_content("0", "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        });
        svr.Get("/section_end_mode", sectionEndModeHandler);
        registerPost("/section_end_mode", sectionEndModeHandler);

        auto playfileJsonHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                QJsonDocument doc;
                QJsonObject obj = doc.object();
                if (m_mpv->getPlaySectionsModel()->currentEditItem()) {
                    m_mpv->getPlaySectionsModel()->currentEditItem()->asJSON(obj);
                }
                doc.setObject(obj);
                res.set_content(doc.toJson(QJsonDocument::Compact).toStdString(), "application/json");
            } else {
                res.set_content("Could not retrieve playlist", "text/plain");
            }
        });
        svr.Get("/playfile_json", playfileJsonHandler);
        registerPost("/playfile_json", playfileJsonHandler);

        auto playlistJsonHandler = onPlayerThread([this](const httplib::Request &, httplib::Response &res) {
            if (m_mpv) {
                QJsonDocument doc;
                QJsonObject obj = doc.object();
                m_mpv->getPlayListModel()->asJSON(obj);
                doc.setObject(obj);
                res.set_content(doc.toJson(QJsonDocument::Compact).toStdString(), "application/json");
            } else {
                res.set_content("Could not retrieve playlist", "text/plain");
            }
        });
        svr.Get("/playlist_json", playlistJsonHandler);
        registerPost("/playlist_json", playlistJsonHandler);

        registerPost("/spin_pitch_up", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int runSpin = -1;
                if (stringToInt(req.get_param_value("on"), runSpin)) {
                    if (runSpin == 1) {
                        Q_EMIT spinPitchUp(true);
                        res.set_content("Pitch Up is On", "text/plain");
                    } else if (runSpin == 0) {
                        Q_EMIT spinPitchUp(false);
                        res.set_content("Pitch Up is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                badRequest(res, "Supply parameter on with value 0 or 1");
            }
        });

        registerPost("/spin_pitch_down", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int runSpin = -1;
                if (stringToInt(req.get_param_value("on"), runSpin)) {
                    if (runSpin == 1) {
                        Q_EMIT spinPitchDown(true);
                        res.set_content("Pitch Down is On", "text/plain");
                    } else if (runSpin == 0) {
                        Q_EMIT spinPitchDown(false);
                        res.set_content("Pitch Down is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                badRequest(res, "Supply parameter on with value 0 or 1");
            }
        });

        registerPost("/spin_yaw_left", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int runSpin = -1;
                if (stringToInt(req.get_param_value("on"), runSpin)) {
                    if (runSpin == 1) {
                        Q_EMIT spinYawLeft(true);
                        res.set_content("Yaw Left is On", "text/plain");
                    } else if (runSpin == 0) {
                        Q_EMIT spinYawLeft(false);
                        res.set_content("Yaw Left is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                badRequest(res, "Supply parameter on with value 0 or 1");
            }
        });

        registerPost("/spin_yaw_right", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int runSpin = -1;
                if (stringToInt(req.get_param_value("on"), runSpin)) {
                    if (runSpin == 1) {
                        Q_EMIT spinYawRight(true);
                        res.set_content("Yaw Right is On", "text/plain");
                    } else if (runSpin == 0) {
                        Q_EMIT spinYawRight(false);
                        res.set_content("Yaw Right is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                badRequest(res, "Supply parameter on with value 0 or 1");
            }
        });

        registerPost("/spin_roll_ccw", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int runSpin = -1;
                if (stringToInt(req.get_param_value("on"), runSpin)) {
                    if (runSpin == 1) {
                        Q_EMIT spinRollCCW(true);
                        res.set_content("Roll CCW is On", "text/plain");
                    } else if (runSpin == 0) {
                        Q_EMIT spinRollCCW(false);
                        res.set_content("Roll CCW is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                badRequest(res, "Supply parameter on with value 0 or 1");
            }
        });

        registerPost("/spin_roll_cw", [this](const httplib::Request &req, httplib::Response &res) {
            if (req.has_param("on")) {
                int runSpin = -1;
                if (stringToInt(req.get_param_value("on"), runSpin)) {
                    if (runSpin == 1) {
                        Q_EMIT spinRollCW(true);
                        res.set_content("Roll CW is On", "text/plain");
                    } else if (runSpin == 0) {
                        Q_EMIT spinRollCW(false);
                        res.set_content("Roll CW is Off", "text/plain");
                    } else {
                        badRequest(res, "Supply parameter on with value 0 or 1");
                    }
                } else {
                    badRequest(res, "Supply parameter on with value 0 or 1");
                }
            } else {
                badRequest(res, "Supply parameter on with value 0 or 1");
            }
        });

        registerPost("/orientation_reset", [this](const httplib::Request &, httplib::Response &res) {
            Q_EMIT orientationAndSpinReset();
            res.set_content("Origin Reset", "text/plain");
        });

        registerPost("/surface_transition", onPlayerThread([this](const httplib::Request &req, httplib::Response &res) {
            Q_EMIT runSurfaceTransition();

            if (m_mpv) {
                res.set_content(std::to_string(m_mpv->surfaceTransitionTime()), "text/plain");
                if (req.has_param("format")) {
                    res.set_content(formatTime(m_mpv->surfaceTransitionTime(), req.get_param_value("format")), "text/plain");
                } else {
                    res.set_content(std::to_string(m_mpv->surfaceTransitionTime()), "text/plain");
                }
            } else {
                res.set_content("0", "text/plain");
            }
        }));

        auto slideNameHandler = onPlayerThread([this](const httplib::Request&, httplib::Response& res) {
            if (m_slidesModel) {
                LayersModel* layer = m_slidesModel->selectedSlide();
                if (layer) {
                    res.set_content(layer->getLayersName().toStdString(), "text/plain");
                }
                else {
                    res.set_content("", "text/plain");
                }
            }
            else {
                res.set_content("", "text/plain");
            }
        });
        svr.Get("/slide_name", slideNameHandler);
        registerPost("/slide_name", slideNameHandler);

        registerPost("/slide_previous", [this](const httplib::Request&, httplib::Response& res) {
            Q_EMIT slidePrevious();
            res.set_content("Previous slide", "text/plain");
        });

        registerPost("/slide_next", [this](const httplib::Request&, httplib::Response& res) {
            Q_EMIT slideNext();
            res.set_content("Next slide", "text/plain");
        });

        // Slide from slide_idx (-1 = master) or slide_name ("master" = master), else the selected slide.
        auto slideFromRequest = [this](const httplib::Request& req, std::string& error) -> LayersModel* {
            if (!m_slidesModel) {
                error = "Could not find reference to SlideModel";
                return nullptr;
            }
            if (req.has_param("slide_idx")) {
                int index = -2;
                if (!stringToInt(req.get_param_value("slide_idx"), index)) {
                    error = "Could not interpret slide_idx as integer.";
                    return nullptr;
                }
                if (index < -1 || index >= m_slidesModel->numberOfSlides()) {
                    error = "Index was out of bounds of slide list";
                    return nullptr;
                }
                return m_slidesModel->slide(index);
            }
            if (req.has_param("slide_name")) {
                std::string slideName = req.get_param_value("slide_name");
                LayersModel* lm = m_slidesModel->slide(slideName);
                if (!lm)
                    error = "Could not find slide with name : " + slideName;
                return lm;
            }
            const int selected = m_slidesModel->selectedSlideIdx();
            if (selected < -1 || selected >= m_slidesModel->numberOfSlides()) {
                error = "No slide selected";
                return nullptr;
            }
            return m_slidesModel->slide(selected);
        };

        // The model emits signals into QML, so it is changed on its own thread.
        auto setSlideSkippedQueued = [](LayersModel* lm, bool skipped) {
            QPointer<LayersModel> model(lm);
            QMetaObject::invokeMethod(lm, [model, skipped]() {
                if (model)
                    model->setSlideSkipped(skipped);
            }, Qt::QueuedConnection);
        };

        auto slideSkippedGetHandler = onPlayerThread([slideFromRequest](const httplib::Request& req, httplib::Response& res) {
            std::string error;
            LayersModel* lm = slideFromRequest(req, error);
            res.set_content(lm ? (lm->slideSkipped() ? "1" : "0") : error, "text/plain");
        });
        svr.Get("/slide_skipped", slideSkippedGetHandler);
        registerPost("/slide_skipped", onPlayerThread([slideFromRequest, setSlideSkippedQueued, slideSkippedGetHandler](const httplib::Request& req, httplib::Response& res) {
            if (!req.has_param("on")) {
                slideSkippedGetHandler(req, res);
                return;
            }
            std::string error;
            LayersModel* lm = slideFromRequest(req, error);
            if (!lm) {
                badRequest(res, error);
                return;
            }
            int value = -1;
            if (!stringToInt(req.get_param_value("on"), value) || (value != 0 && value != 1)) {
                badRequest(res, "Supply parameter on with value 0 or 1");
                return;
            }
            setSlideSkippedQueued(lm, value == 1);
            res.set_content(value == 1 ? "Slide is skipped" : "Slide is not skipped", "text/plain");
        }));
        registerPost("/slide_skip_toggle", onPlayerThread([slideFromRequest, setSlideSkippedQueued](const httplib::Request& req, httplib::Response& res) {
            std::string error;
            LayersModel* lm = slideFromRequest(req, error);
            if (!lm) {
                badRequest(res, error);
                return;
            }
            const bool skipped = !lm->slideSkipped();
            setSlideSkippedQueued(lm, skipped);
            res.set_content(skipped ? "Slide is skipped" : "Slide is not skipped", "text/plain");
        }));

        auto slideVolumeGetHandler = onPlayerThread([slideFromRequest](const httplib::Request& req, httplib::Response& res) {
            std::string error;
            LayersModel* lm = slideFromRequest(req, error);
            res.set_content(lm ? std::to_string(lm->slideVolume()) : error, "text/plain");
        });
        svr.Get("/slide_volume", slideVolumeGetHandler);
        registerPost("/slide_volume", onPlayerThread([slideFromRequest, slideVolumeGetHandler](const httplib::Request& req, httplib::Response& res) {
            if (!req.has_param("level")) {
                slideVolumeGetHandler(req, res);
                return;
            }
            std::string error;
            LayersModel* lm = slideFromRequest(req, error);
            if (!lm) {
                badRequest(res, error);
                return;
            }
            int level = -1;
            if (!stringToInt(req.get_param_value("level"), level) || level < 0 || level > 100) {
                badRequest(res, "Supply parameter level with value 0-100");
                return;
            }
            lm->setSlideVolume(level);
            res.set_content(std::to_string(level), "text/plain");
        }));
        auto slideVolumeFadeHandler = [this, slideFromRequest](bool up) {
            return onPlayerThread([slideFromRequest, up](const httplib::Request& req, httplib::Response& res) {
                std::string error;
                LayersModel* lm = slideFromRequest(req, error);
                if (!lm) {
                    badRequest(res, error);
                    return;
                }
                lm->fadeSlideVolume(up);
                res.set_content(up ? "Fading slide volume up" : "Fading slide volume down", "text/plain");
            });
        };
        registerPost("/slide_volume_fade_up", slideVolumeFadeHandler(true));
        registerPost("/slide_volume_fade_down", slideVolumeFadeHandler(false));

        auto slidesHandler = onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            std::string charsPerItem = "";
            if (req.has_param("charsPerItem")) {
                charsPerItem = req.get_param_value("charsPerItem");
            }
            res.set_content(getSlideItems(charsPerItem), "text/plain");
        });
        svr.Get("/slides", slidesHandler);
        registerPost("/slides", slidesHandler);

        auto playingInSlidesHandler = onPlayerThread([this](const httplib::Request&, httplib::Response& res) {
            res.set_content(getPlaylingItemIndexFromSlides(), "text/plain");
        });
        svr.Get("/playing_in_slides", playingInSlidesHandler);
        registerPost("/playing_in_slides", playingInSlidesHandler);

        auto resetSlidesToStartHandler = [this](const httplib::Request&, httplib::Response& res) {
            Q_EMIT resetSlidesToStart();
            res.set_content("Reset slides to start position", "text/plain");
        };
        svr.Get("/slides_reset_to_start", resetSlidesToStartHandler);
        registerPost("/slides_reset_to_start", resetSlidesToStartHandler);
        
        registerPost("/select_from_slides", [this](const httplib::Request& req, httplib::Response& res) {
            int index = -1;
            if (!readIndex(req, res, 0, [this]() { return m_slidesModel ? m_slidesModel->numberOfSlides() : 0; }, index))
                return;
            Q_EMIT selectFromSlides(index);
            res.set_content("Selecting slide with index: " + std::to_string(index), "text/plain");
        });

        registerPost("/load_from_slides", [this](const httplib::Request& req, httplib::Response& res) {
            int index = -1;
            if (!readIndex(req, res, 0, [this]() { return m_slidesModel ? m_slidesModel->numberOfSlides() : 0; }, index))
                return;
            Q_EMIT loadFromSlides(index);
            res.set_content("Loading slide with index: " + std::to_string(index), "text/plain");
        });

        auto layersHandler = onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            std::string charsPerItem = "";
            if (req.has_param("charsPerItem")) {
                charsPerItem = req.get_param_value("charsPerItem");
            }
            if (req.has_param("slide_name")) {
                std::string slideName = req.get_param_value("slide_name");
                res.set_content(getLayerItems(slideName, charsPerItem), "text/plain");
            }
            else if (req.has_param("slide_idx")) {
                std::string slideIdx = req.get_param_value("slide_idx");
                int index;
                if (stringToInt(slideIdx, index)) {
                    res.set_content(getLayerItems(index, charsPerItem), "text/plain");
                }
                else {
                    badRequest(res, "Could not interpret index parameter");
                }
            }
            else {
                res.set_content("Missing slide_name or slide_idx parameter", "text/plain");
            }
        });
        svr.Get("/layers", layersHandler);
        registerPost("/layers", layersHandler);

        // On/off/transition state of the selected slide's layers, as the layer_states event topic
        // sends it. Reads the event feed's cached value, so this thread never touches the models.
        auto layerStatesHandler = [this](const httplib::Request& req, httplib::Response& res) {
            int charsPerItem = 0;
            if (req.has_param("charsPerItem")
                && (!stringToInt(req.get_param_value("charsPerItem"), charsPerItem) || charsPerItem < 0 || charsPerItem > 4096)) {
                res.status = 400;
                res.set_content("charsPerItem must be an integer from 0 to 4096", "text/plain");
                return;
            }
            if (!m_eventFeed) {
                res.status = 503;
                return;
            }
            const QString topic = QStringLiteral("layer_states");
            const QJsonValue value = m_eventFeed->read({topic}).value(QStringLiteral("values")).toObject().value(topic);
            if (value.isUndefined()) {
                res.status = 503;
                res.set_content("Layer states are not available yet", "text/plain");
                return;
            }
            res.set_content(ControlEventFeed::formatLayerStates(value, charsPerItem).toStdString(), "text/plain");
        };
        svr.Get("/layer_states", layerStatesHandler);
        registerPost("/layer_states", layerStatesHandler);

        auto layerVolumeGetHandler = onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            LayersModel* layerModel = nullptr;
            int layerIdx = -1;
            std::shared_ptr<BaseLayer> layer;
            res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
            if (layer) {
                res.set_content(std::to_string(layer->volume()), "text/plain");
            }
        });
        svr.Get("/layer_volume", layerVolumeGetHandler);
        registerPost("/layer_volume", onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            LayersModel* layerModel = nullptr;
            int layerIdx = -1;
            std::shared_ptr<BaseLayer> layer;
            res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
            if (!layer)
                res.status = 400;
            else {
                if (req.has_param("level")) {
                    int volumeLevel = 0;
                    if (!stringToInt(req.get_param_value("level"), volumeLevel) || volumeLevel < 0 || volumeLevel > 100)
                        return badRequest(res, "Expected level from 0 to 100");
                    layer->setVolume(volumeLevel);
                    if (layerModel) layerModel->updateLayerRow(layer.get());
                }
                res.set_content(std::to_string(layer->volume()), "text/plain");
            }
        }));

        auto layerVisibilityGetHandler = onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            LayersModel* layerModel = nullptr;
            int layerIdx = -1;
            std::shared_ptr<BaseLayer> layer;
            res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
            if (layer) {
                res.set_content(std::to_string(qRound(layer->alpha() * 100.f)), "text/plain");
            }
        });
        svr.Get("/layer_visibility", layerVisibilityGetHandler);
        registerPost("/layer_visibility", onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            LayersModel* layerModel = nullptr;
            int layerIdx = -1;
            std::shared_ptr<BaseLayer> layer;
            res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
            if (!layer)
                res.status = 400;
            else {
                if (req.has_param("value")) {
                    int value = 0;
                    if (!stringToInt(req.get_param_value("value"), value) || value < 0 || value > 100)
                        return badRequest(res, "Expected value from 0 to 100");
                    layer->setAlpha(static_cast<float>(value) * 0.01f);
                    if (layerModel) layerModel->updateLayerRow(layer.get());
                }
                res.set_content(std::to_string(qRound(layer->alpha() * 100.f)), "text/plain");
            }
        }));

        // Fades a layer in or out as double-clicking it does, with its entrance or exit effects when it has them.
        auto layerFadeHandler = [this](bool show) {
            return onPlayerThread([this, show](const httplib::Request& req, httplib::Response& res) {
                LayersModel* layerModel = nullptr;
                int layerIdx = -1;
                std::shared_ptr<BaseLayer> layer;
                res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
                if (!layer || !layerModel) {
                    return;
                }
                std::shared_ptr<BaseLayer> parent = layerModel->layerShared(layerIdx);
                int subLayerIdx = -1;
                if (parent && parent != layer) {
                    const auto subLayers = parent->getSubLayers();
                    for (size_t i = 0; i < subLayers.size(); ++i) {
                        if (subLayers[i] == layer) {
                            subLayerIdx = static_cast<int>(i);
                            break;
                        }
                    }
                }
                // The fade runs on the model's timer, so start it on the model's thread.
                QPointer<LayersModel> model(layerModel);
                QPointer<SlidesModel> slides(m_slidesModel);
                QMetaObject::invokeMethod(layerModel, [model, slides, parent, show, subLayerIdx]() {
                    if (model && model->fadeLayer(parent.get(), show, subLayerIdx) && slides) {
                        slides->setNeedsSync(true);
                    }
                }, Qt::QueuedConnection);
                res.set_content(show ? "Fading layer in" : "Fading layer out", "text/plain");
            });
        };
        registerPost("/layer_fade_in", layerFadeHandler(true));
        registerPost("/layer_fade_out", layerFadeHandler(false));
        // Former names, kept so existing integrations keep working.
        registerPost("/layer_fade_up", layerFadeHandler(true));
        registerPost("/layer_fade_down", layerFadeHandler(false));

        auto layerPlaneGetHandler = onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            LayersModel* layerModel = nullptr;
            int layerIdx = -1;
            std::shared_ptr<BaseLayer> layer;
            res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
            if (layer) {
                    std::string returnString = "";
                    // Guard against unsigned underflow when fewer than 2 params provided
                    size_t countParams = req.params.size() > 2 ? req.params.size() - 2 : 0;
                    size_t count = 0;
                    if (req.has_param("azimuth")) {
                        returnString += std::to_string(static_cast<int>(layer->planeAzimuth()));
                        count++;
                        if (count < countParams) returnString += "\n";
                    }
                    if (req.has_param("elevation")) {
                        returnString += std::to_string(static_cast<int>(layer->planeElevation()));
                        count++;
                        if (count < countParams) returnString += "\n";
                    }
                    if (req.has_param("roll")) {
                        returnString += std::to_string(static_cast<int>(layer->planeRoll()));
                        count++;
                        if (count < countParams) returnString += "\n";
                    }
                    if (req.has_param("distance")) {
                        returnString += std::to_string(static_cast<int>(layer->planeDistance()));
                        count++;
                        if (count < countParams) returnString += "\n";
                    }
                    if (req.has_param("horizontal")) {
                        returnString += std::to_string(static_cast<int>(layer->planeHorizontal()));
                        count++;
                        if (count < countParams) returnString += "\n";
                    }
                    if (req.has_param("vertical")) {
                        returnString += std::to_string(static_cast<int>(layer->planeVertical()));
                        count++;
                        if (count < countParams) returnString += "\n";
                    }
                    for (const auto &parameter : {"circular", "centreDegrees", "widthDegrees"}) {
                        if (!req.has_param(parameter)) continue;
                        if (count > 0 && !returnString.empty() && returnString.back() != '\n') returnString += "\n";
                        if (std::string(parameter) == "circular") returnString += layer->planeCircular() ? "1" : "0";
                        else if (std::string(parameter) == "centreDegrees") returnString += std::to_string(layer->planeCentreDegrees());
                        else returnString += std::to_string(layer->planeWidthDegrees());
                        ++count;
                    }
                    res.set_content(returnString, "text/plain");
            }
        });
        svr.Get("/layer_plane", layerPlaneGetHandler);
        registerPost("/layer_plane", onPlayerThread([this](const httplib::Request& req, httplib::Response& res) {
            LayersModel* layerModel = nullptr;
            int layerIdx = -1;
            std::shared_ptr<BaseLayer> layer;
            res.set_content(getLayerFromRequest(req, layerModel, layerIdx, layer), "text/plain");
            if (!layer)
                res.status = 400;
            else {
                    // Empty parameters request a read. Validate all others before changing any property.
                    for (const auto key : {"azimuth", "elevation", "roll", "distance", "horizontal", "vertical"}) {
                        int value = 0;
                        if (req.has_param(key) && !req.get_param_value(key).empty() && !stringToInt(req.get_param_value(key), value))
                            return badRequest(res, std::string("Expected integer for ") + key);
                    }
                    double centreDegrees = layer->planeCentreDegrees(), widthDegrees = layer->planeWidthDegrees();
                    bool circular = layer->planeCircular();
                    if (req.has_param("circular") && !req.get_param_value("circular").empty()) {
                        const auto value = req.get_param_value("circular");
                        if (value != "0" && value != "1" && value != "true" && value != "false") {
                            res.status = 400; res.set_content("circular must be 0, 1, true or false", "text/plain"); return;
                        }
                        circular = value == "1" || value == "true";
                    }
                    for (const auto &parameter : {"centreDegrees", "widthDegrees"}) {
                        if (!req.has_param(parameter) || req.get_param_value(parameter).empty()) continue;
                        bool valid = false;
                        const double value = QString::fromStdString(req.get_param_value(parameter)).toDouble(&valid);
                        if (!valid || !std::isfinite(value) || (std::string(parameter) == "widthDegrees" && (value <= 0 || value > 360))) {
                            res.status = 400; res.set_content("Expected finite degrees; widthDegrees must be greater than 0 and at most 360", "text/plain"); return;
                        }
                        if (std::string(parameter) == "centreDegrees") centreDegrees = value; else widthDegrees = value;
                    }
                    const BaseLayer::Placement placementBefore = layer->placement();
                    bool updateLayer = false;
                    std::string returnString = "";
                    // Guard against unsigned underflow when fewer than 2 params provided
                    size_t countParams = req.params.size() > 2 ? req.params.size() - 2 : 0;
                    size_t count = 0;
                    if (req.has_param("azimuth")) {
                        int value = 0;
                        if (stringToInt(req.get_param_value("azimuth"), value)) {
                            layer->setPlaneAzimuth(static_cast<double>(value));
                            updateLayer = true;
                        }
                        returnString += std::to_string(static_cast<int>(layer->planeAzimuth()));
                        count++;
                        if (count < countParams)
                            returnString += "\n";
                    }
                    if (req.has_param("elevation")) {
                        int value = 0;
                        if (stringToInt(req.get_param_value("elevation"), value)) {
                            layer->setPlaneElevation(static_cast<double>(value));
                            updateLayer = true;
                        }
                        returnString += std::to_string(static_cast<int>(layer->planeElevation()));
                        count++;
                        if (count < countParams)
                            returnString += "\n";
                    }
                    if (req.has_param("roll")) {
                        int value = 0;
                        if (stringToInt(req.get_param_value("roll"), value)) {
                            layer->setPlaneRoll(static_cast<double>(value));
                            updateLayer = true;
                        }
                        returnString += std::to_string(static_cast<int>(layer->planeRoll()));
                        count++;
                        if (count < countParams)
                            returnString += "\n";
                    }
                    if (req.has_param("distance")) {
                        int value = 0;
                        if (stringToInt(req.get_param_value("distance"), value)) {
                            layer->setPlaneDistance(static_cast<double>(value));
                            updateLayer = true;
                        }
                        returnString += std::to_string(static_cast<int>(layer->planeDistance()));
                        count++;
                        if (count < countParams)
                            returnString += "\n";
                    }
                    if (req.has_param("horizontal")) {
                        int value = 0;
                        if (stringToInt(req.get_param_value("horizontal"), value)) {
                            layer->setPlaneHorizontal(static_cast<double>(value));
                            updateLayer = true;
                        }
                        returnString += std::to_string(static_cast<int>(layer->planeHorizontal()));
                        count++;
                        if (count < countParams)
                            returnString += "\n";
                    }
                    if (req.has_param("vertical")) {
                        int value = 0;
                        if (stringToInt(req.get_param_value("vertical"), value)) {
                            layer->setPlaneVertical(static_cast<double>(value));
                            updateLayer = true;
                        }
                        returnString += std::to_string(static_cast<int>(layer->planeVertical()));
                        count++;
                        if (count < countParams)
                            returnString += "\n";
                    }
                    if (req.has_param("circular") && !req.get_param_value("circular").empty()) { layer->setPlaneCircular(circular); updateLayer = true; }
                    if (req.has_param("centreDegrees") && !req.get_param_value("centreDegrees").empty()) { layer->setPlaneCentreDegrees(centreDegrees); updateLayer = true; }
                    if (req.has_param("widthDegrees") && !req.get_param_value("widthDegrees").empty()) { layer->setPlaneWidthDegrees(widthDegrees); updateLayer = true; }
                    for (const auto &parameter : {"circular", "centreDegrees", "widthDegrees"}) {
                        if (!req.has_param(parameter)) continue;
                        if (count > 0 && !returnString.empty() && returnString.back() != '\n') returnString += "\n";
                        if (std::string(parameter) == "circular") returnString += layer->planeCircular() ? "1" : "0";
                        else if (std::string(parameter) == "centreDegrees") returnString += std::to_string(layer->planeCentreDegrees());
                        else returnString += std::to_string(layer->planeWidthDegrees());
                        ++count;
                    }
                    if (updateLayer) {
                        if (layerModel) layerModel->updateLayerRow(layer.get());
                        if (m_slidesModel) m_slidesModel->recordPlacementEdited(layer, 0, placementBefore);
                    }
                    res.set_content(returnString, "text/plain");
            }
        }));

#ifdef WEB_VIEWS_SUPPORT
        setupPresenterRoutes();
        setupMovieRoutes();
        setupLayerViewRoutes();
        // The start page with links to the views (web/views_mode), also the page at the root.
        mountWebApp("/views", QStringLiteral("views_mode"));
        svr.Get("/", [](const httplib::Request &, httplib::Response &res) { res.set_redirect("/views/"); });
        // The name of this cluster and the other C-Play clusters to link to, from "clusters"
        // ([{"name", "url"}]) in http-server-conf.json. The same list can be on every master: the
        // entry whose url points at this computer (one of its IP addresses or its host name, and
        // the port of this server if the url has one) is this cluster and is left out. An optional
        // "clusterName" names this cluster explicitly instead.
        {
            QString clusterName = httpServerConf.value(QStringLiteral("clusterName")).toString().trimmed();
            const bool namedInConf = !clusterName.isEmpty();
            const QList<QHostAddress> localAddresses = QNetworkInterface::allAddresses();
            const QString localHostName = QHostInfo::localHostName();
            const auto isLocal = [&](const QHostAddress &address) {
                if (address.isLoopback()) return true;
                for (const QHostAddress &local : localAddresses) {
                    if (local.isEqual(address, QHostAddress::TolerantConversion)) return true;
                }
                return false;
            };
            const auto pointsAtThisServer = [&](const QUrl &url) {
                if (url.port() != -1 && url.port() != portServer) return false;
                const QString host = url.host();
                const QHostAddress address(host);
                if (!address.isNull()) return isLocal(address);
                if (host.compare(localHostName, Qt::CaseInsensitive) == 0 || host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0)
                    return true;
                const QList<QHostAddress> resolved = QHostInfo::fromName(host).addresses();
                return std::any_of(resolved.cbegin(), resolved.cend(), isLocal);
            };
            QJsonArray otherClusters;
            for (const auto &value : httpServerConf.value(QStringLiteral("clusters")).toArray()) {
                const QString name = value[QStringLiteral("name")].toString().trimmed();
                const QUrl url(value[QStringLiteral("url")].toString().trimmed());
                if (!url.isValid() || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) continue;
                if (namedInConf) {
                    if (name == clusterName) continue;
                } else if (pointsAtThisServer(url)) {
                    if (clusterName.isEmpty()) clusterName = name.isEmpty() ? url.host() : name;
                    continue;
                }
                otherClusters.append(QJsonObject{{QStringLiteral("name"), name.isEmpty() ? url.host() : name},
                    {QStringLiteral("url"), url.toString()}});
            }
            const std::string clusters = QJsonDocument(QJsonObject{{QStringLiteral("name"), clusterName},
                {QStringLiteral("clusters"), otherClusters}}).toJson(QJsonDocument::Compact).toStdString();
            svr.Get("/clusters", [clusters](const httplib::Request &, httplib::Response &res) {
                res.set_content(clusters, "application/json");
            });
        }
        svr.set_file_request_handler([](const httplib::Request &, httplib::Response &res) {
            res.set_header("Cache-Control", "no-cache");
        });
#endif
    }
}

#ifdef WEB_VIEWS_SUPPORT
// The JSON result of a runOnThreadOf call, 503 when C-Play did not respond.
static void sendJson(httplib::Response &res, const std::optional<QJsonObject> &obj) {
    if (!obj) {
        res.status = 503;
        res.set_content("C-Play did not respond", "text/plain");
        return;
    }
    res.set_header("Cache-Control", "no-store");
    res.set_content(QJsonDocument(*obj).toJson(QJsonDocument::Compact).toStdString(), "application/json");
}

// The presenter view (web/presentation_mode) and the API it uses. The models are only used on
// the GUI thread, through runOnThreadOf.
void HttpServerThread::setupPresenterRoutes() {
    const auto slideIndex = [](const httplib::Request &req, int fallback) {
        int index = fallback;
        if (req.has_param("index") && !stringToInt(req.get_param_value("index"), index))
            return -2;
        return index;
    };

    svr.Get("/presentation_state", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        sendJson(res, runOnThreadOf<QJsonObject>(m_presenter, [presenter]() { return presenter ? presenter->state() : QJsonObject(); }));
    });

    svr.Get("/slide_thumbnail", [this, slideIndex](const httplib::Request &req, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        const int index = slideIndex(req, -2);
        const auto image = runOnThreadOf<QByteArray>(m_presenter, [presenter, index]() {
            return presenter ? presenter->thumbnail(index) : QByteArray();
        });
        if (!image || image->isEmpty()) {
            res.status = 404;
            res.set_content("No thumbnail for this slide", "text/plain");
            return;
        }
        // Thumbnails are addressed with their revision (?rev=), so a URL never changes content.
        res.set_header("Cache-Control", req.has_param("rev") ? "public, max-age=31536000, immutable" : "no-store");
        res.set_content(image->toStdString(), image->startsWith("\x89PNG") ? "image/png" : "image/jpeg");
    });

    // Notes in the body (UTF-8 text) or in the notes parameter.
    registerPost("/slide_notes", [this, slideIndex](const httplib::Request &req, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        const int index = slideIndex(req, -2);
        const QString notes = QString::fromStdString(req.has_param("notes") ? req.get_param_value("notes") : req.body);
        const auto ok = runOnThreadOf<bool>(m_presenter, [presenter, index, notes]() {
            return presenter && presenter->setNotes(index, notes);
        });
        if (ok && !*ok) res.status = 400;
        sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
    });

    // Renders the slide, by default the triggered one, with the master view camera as its thumbnail.
    registerPost("/slide_thumbnail_update", [this, slideIndex](const httplib::Request &req, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        QPointer<SlidesModel> slides(m_slidesModel);
        const int requested = slideIndex(req, -3);
        const auto result = runOnThreadOf<QJsonObject>(m_presenter, [presenter, slides, requested]() {
            const int index = requested == -3 && slides ? slides->triggeredSlideIdx() : requested;
            const bool ok = presenter && presenter->captureThumbnail(index);
            return QJsonObject{{QStringLiteral("ok"), ok}, {QStringLiteral("index"), index}};
        });
        if (result && !result->value(QStringLiteral("ok")).toBool()) res.status = 409;
        sendJson(res, result);
    });

    registerPost("/presentation_save", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        const auto ok = runOnThreadOf<bool>(m_presenter, [presenter]() { return presenter && presenter->save(); });
        if (ok && !*ok) res.status = 409;
        sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
    });

    svr.Get("/presentation_recent", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        sendJson(res, runOnThreadOf<QJsonObject>(m_presenter, [presenter]() { return presenter ? presenter->recentPresentations() : QJsonObject(); }));
    });

    // Opens path, one of the recent presentations (/presentation_recent).
    registerPost("/presentation_open_recent", [this](const httplib::Request &req, httplib::Response &res) {
        QPointer<PresenterController> presenter(m_presenter);
        const QString path = QString::fromStdString(req.get_param_value("path"));
        const auto ok = runOnThreadOf<bool>(m_presenter, [presenter, path]() { return presenter && presenter->openRecentPresentation(path); });
        if (ok && !*ok) res.status = 400;
        sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
    });

    mountWebApp("/presenter", QStringLiteral("presentation_mode"));
}

// The movie view (web/movie_mode): the playlist and its sections, and cues into them.
void HttpServerThread::setupMovieRoutes() {

    svr.Get("/movie_state", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<MovieController> movie(m_movie);
        sendJson(res, runOnThreadOf<QJsonObject>(m_movie, [movie]() { return movie ? movie->state() : QJsonObject(); }));
    });

    // The audio tracks and duration of playlist item index, also when it is not loaded.
    svr.Get("/movie_media", [this](const httplib::Request &req, httplib::Response &res) {
        int index = -1;
        if (!req.has_param("index") || !stringToInt(req.get_param_value("index"), index)) {
            res.status = 400;
            res.set_content("Invalid index parameter", "text/plain");
            return;
        }
        QPointer<MovieController> movie(m_movie);
        const auto source = runOnThreadOf<QJsonObject>(m_movie, [movie, index]() { return movie ? movie->mediaSource(index) : QJsonObject(); });
        if (!source) {
            sendJson(res, std::nullopt);
            return;
        }
        if (source->isEmpty()) {
            res.status = 400;
            res.set_content("No playlist item with that index", "text/plain");
            return;
        }
        const QJsonObject info = MovieController::mediaInfo(*source);
        if (info.isEmpty()) {
            res.status = 422;
            res.set_content("Could not open the file of that item", "text/plain");
            return;
        }
        sendJson(res, std::optional<QJsonObject>(info));
    });

    // Loads playlist item index (or keeps the loaded file without it) at section (-1 for none)
    // and/or position (seconds), selects audio track audio, then plays (play=1) or pauses (play=0).
    auto cueHandler = [this](bool prepare) {
        return [this, prepare](const httplib::Request &req, httplib::Response &res) {
            int index = -1, section = -2, play = -1, audio = -1;
            double position = -1;
            if ((req.has_param("index") && !stringToInt(req.get_param_value("index"), index))
                || (req.has_param("section") && !stringToInt(req.get_param_value("section"), section))
                || (req.has_param("position") && (!stringToDouble(req.get_param_value("position"), position)
                    || (position < 0 && !(prepare && position == -1))))
                || (req.has_param("play") && (!stringToInt(req.get_param_value("play"), play) || (play != 0 && play != 1)))
                || (req.has_param("audio") && (!stringToInt(req.get_param_value("audio"), audio) || audio < -1))) {
                res.status = 400;
                res.set_content("Invalid index, section, position, play or audio parameter", "text/plain");
                return;
            }
            QPointer<MovieController> movie(m_movie);
            if (prepare) {
                const auto id = runOnThreadOf<int>(m_movie, [movie, index, section, position, audio]() {
                    return movie ? movie->prepare(index, section, position, audio) : 0;
                });
                if (id && !*id) res.status = 409;
                sendJson(res, id ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("id"), *id}}) : std::nullopt);
                return;
            }
            const auto ok = runOnThreadOf<bool>(m_movie, [movie, index, section, position, play, audio]() {
                return movie && movie->cue(index, section, position, play, audio);
            });
            if (ok && !*ok) res.status = 400;
            sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
        };
    };
    registerPost("/movie_cue", cueHandler(false));
    registerPost("/movie_prepare", cueHandler(true));

    auto standbyHandler = [this](bool take) {
        return [this, take](const httplib::Request &req, httplib::Response &res) {
            int id = 0, play = -1;
            if (!stringToInt(req.get_param_value("id"), id) || id < 1 ||
                (req.has_param("play") && (!stringToInt(req.get_param_value("play"), play) || play < -1 || play > 1))) {
                res.status = 400;
                return;
            }
            QPointer<MovieController> movie(m_movie);
            const auto ok = runOnThreadOf<bool>(m_movie, [movie, id, play, take]() {
                return movie && (take ? movie->take(id, play) : movie->discard(id));
            });
            if (ok && !*ok) {
                res.status = 409;
                res.set_content("The prepared video changed or is not ready", "text/plain");
                return;
            }
            sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
        };
    };
    registerPost("/movie_take", standbyHandler(true));
    registerPost("/movie_discard", standbyHandler(false));

    svr.Get("/movie_recent", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<MovieController> movie(m_movie);
        sendJson(res, runOnThreadOf<QJsonObject>(m_movie, [movie]() { return movie ? movie->recentFiles() : QJsonObject(); }));
    });

    // Loads path, one of the recent playlists or media files (/movie_recent).
    registerPost("/movie_open_recent", [this](const httplib::Request &req, httplib::Response &res) {
        QPointer<MovieController> movie(m_movie);
        const QString path = QString::fromStdString(req.get_param_value("path"));
        const auto ok = runOnThreadOf<bool>(m_movie, [movie, path]() { return movie && movie->openRecentFile(path); });
        if (ok && !*ok) res.status = 400;
        sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
    });

    // Cue lists (*.cplaycue) of the movie view, in the cue list location. Files, not control actions.
    svr.Get("/movie_cuelists", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<MovieController> movie(m_movie);
        sendJson(res, runOnThreadOf<QJsonObject>(m_movie, [movie]() { return movie ? movie->cueLists() : QJsonObject(); }));
    });

    svr.Get("/movie_cuelist", [this](const httplib::Request &req, httplib::Response &res) {
        QPointer<MovieController> movie(m_movie);
        const QString name = QString::fromStdString(req.get_param_value("name"));
        struct Result { QJsonObject cueList; QString error; int status = 200; };
        const auto result = runOnThreadOf<Result>(m_movie, [movie, name]() {
            Result r;
            if (movie) r.cueList = movie->loadCueList(name, &r.error, &r.status);
            return r;
        });
        if (result && !result->error.isEmpty()) {
            res.status = result->status;
            res.set_content(result->error.toStdString(), "text/plain");
            return;
        }
        res.set_header("Cache-Control", "no-store");
        sendJson(res, result ? std::optional<QJsonObject>(result->cueList) : std::nullopt);
    });

    // Body: the cue list as JSON, an object with a cues array.
    svr.Post("/movie_cuelist", [this](const httplib::Request &req, httplib::Response &res) {
        if (req.body.size() > 4 * 1024 * 1024) {
            res.status = 413;
            res.set_content("The cue list is too large", "text/plain");
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(req.body));
        if (!doc.isObject() || !doc.object().value(QStringLiteral("cues")).isArray()) {
            res.status = 400;
            res.set_content("Post a JSON object with a cues array", "text/plain");
            return;
        }
        QPointer<MovieController> movie(m_movie);
        const QString name = QString::fromStdString(req.get_param_value("name"));
        const QJsonObject cueList = doc.object();
        struct Result { QString error; int status = 200; };
        const auto result = runOnThreadOf<Result>(m_movie, [movie, name, cueList]() {
            Result r;
            if (movie) r.error = movie->saveCueList(name, cueList, &r.status);
            return r;
        });
        if (result && !result->error.isEmpty()) {
            res.status = result->status;
            res.set_content(result->error.toStdString(), "text/plain");
            return;
        }
        sendJson(res, result ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), true}}) : std::nullopt);
    });

    // Seek preview: a small JPEG of playlist item index (-1: the loaded file) at position (seconds),
    // width pixels wide (default 320), for hovering over a timeline. The keyframe at or before the
    // position (see SeekPreview). 204 when there is no picture: not a video, no ffmpeg, too slow.
    // Not a control action, and it needs no WebRTC.
    svr.Get("/movie_preview/thumbnail", [this](const httplib::Request &req, httplib::Response &res) {
        int index = -1, width = 320;
        double position = 0;
        if ((req.has_param("index") && !stringToInt(req.get_param_value("index"), index))
            || (req.has_param("position") && (!stringToDouble(req.get_param_value("position"), position) || position < 0))
            || (req.has_param("width") && !stringToInt(req.get_param_value("width"), width))) {
            res.status = 400;
            res.set_content("Invalid index, position or width parameter", "text/plain");
            return;
        }
        QPointer<MovieController> movie(m_movie);
        const auto source = runOnThreadOf<SeekPreview::Request>(m_movie, [movie, index]() {
            SeekPreview::Request request;
            if (movie)
                request.file = movie->mediaFile(index);
            return request;
        });
        if (!source) {
            res.status = 503;
            res.set_content("C-Play did not respond", "text/plain");
            return;
        }
        SeekPreview::Request request = *source;
        request.seconds = position;
        request.width = width;
        const QByteArray jpeg = SeekPreview::instance()->frameBlocking(request, 6000);
        if (jpeg.isEmpty()) {
            res.status = 204;
            res.set_header("Cache-Control", "no-store");
            return;
        }
        // The address names the item, not the file: a short cache, for hovering back and forth.
        res.set_header("Cache-Control", "private, max-age=60");
        res.set_content(jpeg.constData(), static_cast<size_t>(jpeg.size()), "image/jpeg");
    });

#ifdef MOVIE_PREVIEW_SUPPORT
    // Pictures of the movie view over WebRTC (see MoviePreviewStreamer), not control actions.
    svr.Get("/movie_preview", [](const httplib::Request &, httplib::Response &res) {
        MoviePreviewStreamer *preview = MoviePreviewStreamer::instance();
        sendJson(res, preview ? preview->status() : QJsonObject{{QStringLiteral("available"), false}});
    });

    // Body: the browser's SDP offer, ICE gathering complete. feed=live (what plays) or prepare
    // (the cued picture). Answers {id, sdp}; post the id to /movie_preview/close when done.
    svr.Post("/movie_preview/offer", [](const httplib::Request &req, httplib::Response &res) {
        MoviePreviewStreamer *preview = MoviePreviewStreamer::instance();
        const std::string feed = req.get_param_value("feed");
        if (!preview || (feed != "live" && feed != "prepare") || req.body.empty()) {
            res.status = preview ? 400 : 503;
            res.set_content(preview ? "Post an SDP offer with feed=live or feed=prepare" : "Previews are not available", "text/plain");
            return;
        }
        const auto answer = preview->answer(feed == "live" ? MoviePreviewStreamer::Feed::Live : MoviePreviewStreamer::Feed::Prepare, req.body);
        if (!answer.error.empty()) {
            res.status = 503;
            res.set_content(answer.error, "text/plain");
            return;
        }
        sendJson(res, QJsonObject{{QStringLiteral("id"), QString::fromStdString(answer.sessionId)},
            {QStringLiteral("sdp"), QString::fromStdString(answer.sdp)}});
    });

    svr.Post("/movie_preview/close", [](const httplib::Request &req, httplib::Response &res) {
        if (MoviePreviewStreamer *preview = MoviePreviewStreamer::instance())
            preview->close(req.get_param_value("id"));
        sendJson(res, QJsonObject{{QStringLiteral("ok"), true}});
    });

    // Shows playlist item index (-1: the loaded file) at position (seconds) in the prepare feed,
    // playing on from there with play=1.
    svr.Post("/movie_preview/prepare", [this](const httplib::Request &req, httplib::Response &res) {
        int index = -1, play = 0;
        double position = 0;
        if ((req.has_param("index") && !stringToInt(req.get_param_value("index"), index))
            || (req.has_param("position") && (!stringToDouble(req.get_param_value("position"), position) || position < 0))
            || (req.has_param("play") && (!stringToInt(req.get_param_value("play"), play) || (play != 0 && play != 1)))) {
            res.status = 400;
            res.set_content("Invalid index, position or play parameter", "text/plain");
            return;
        }
        QPointer<MovieController> movie(m_movie);
        const auto file = runOnThreadOf<QString>(m_movie, [movie, index]() { return movie ? movie->mediaFile(index) : QString(); });
        MoviePreviewStreamer *preview = MoviePreviewStreamer::instance();
        if (!file || !preview) {
            sendJson(res, std::nullopt);
            return;
        }
        preview->prepare(*file, position, play == 1);
        sendJson(res, QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("file"), !file->isEmpty()}});
    });
#else
    svr.Get("/movie_preview", [](const httplib::Request &, httplib::Response &res) {
        sendJson(res, QJsonObject{{QStringLiteral("available"), false}});
    });
#endif

    mountWebApp("/movie", QStringLiteral("movie_mode"));
}

// The layer view (web/layer_mode) and the API it uses, through runOnThreadOf like the presenter view.
void HttpServerThread::setupLayerViewRoutes() {
    registerPost("/layerview_pointer", [](const httplib::Request &req, httplib::Response &res) {
        if (!DomePointer::State::instance().submit(req.body)) {
            res.status = 400;
            res.set_content("Invalid dome pointer mark", "text/plain");
            return;
        }
        res.status = 204;
    });

    // The slide (-1 is the master), row and duplicate (optional "sub", 0 = the layer itself)
    // of the layer a request is about.
    const auto layerOf = [](const httplib::Request &req, int &slide, int &row, int &sub) {
        sub = 0;
        return req.has_param("slide") && stringToInt(req.get_param_value("slide"), slide)
            && req.has_param("row") && stringToInt(req.get_param_value("row"), row)
            && (!req.has_param("sub") || (stringToInt(req.get_param_value("sub"), sub) && sub >= 0));
    };

    svr.Get("/layerview_state", [this](const httplib::Request &, httplib::Response &res) {
        QPointer<LayerViewController> layerView(m_layerView);
        sendJson(res, runOnThreadOf<QJsonObject>(m_layerView, [layerView]() { return layerView ? layerView->state() : QJsonObject(); }));
    });

    // Sets plane values (azimuth, elevation, roll, distance, horizontal, vertical, width, height,
    // centreDegrees, widthDegrees) and/or the volume of a layer. Answers the layer as in the state.
    registerPost("/layerview_layer", [this, layerOf](const httplib::Request &req, httplib::Response &res) {
        int slide = -2, row = -1, sub = 0;
        if (!layerOf(req, slide, row, sub)) {
            res.status = 400;
            res.set_content("Invalid slide, row or sub parameter", "text/plain");
            return;
        }
        QJsonObject values;
        for (const auto &[key, value] : req.params) {
            if (key != "slide" && key != "row" && key != "sub")
                values.insert(QString::fromStdString(key), QString::fromStdString(value));
        }
        QPointer<LayerViewController> layerView(m_layerView);
        const auto layer = runOnThreadOf<QJsonObject>(m_layerView, [layerView, slide, row, sub, values]() {
            return layerView ? layerView->setLayerValues(slide, row, sub, values) : QJsonObject();
        });
        if (layer && layer->contains(QStringLiteral("error"))) {
            res.status = 400;
            res.set_content(layer->value(QStringLiteral("error")).toString().toStdString(), "text/plain");
            return;
        }
        sendJson(res, layer);
    });

    // Fades a layer up (on=1) or down (on=0), as double-clicking it in C-Play does.
    registerPost("/layerview_fade", [this, layerOf](const httplib::Request &req, httplib::Response &res) {
        int slide = -2, row = -1, sub = 0, on = -1;
        if (!layerOf(req, slide, row, sub) || !req.has_param("on") || !stringToInt(req.get_param_value("on"), on) || (on != 0 && on != 1)) {
            res.status = 400;
            res.set_content("Invalid slide, row, sub or on parameter", "text/plain");
            return;
        }
        QPointer<LayerViewController> layerView(m_layerView);
        const auto ok = runOnThreadOf<bool>(m_layerView, [layerView, slide, row, sub, on]() {
            return layerView && layerView->fadeLayer(slide, row, sub, on == 1);
        });
        if (ok && !*ok) res.status = 400;
        sendJson(res, ok ? std::optional<QJsonObject>(QJsonObject{{QStringLiteral("ok"), *ok}}) : std::nullopt);
    });

    // Not at /layers/: GET /layers is the layer list of the HTTP API.
    mountWebApp("/layerview", QStringLiteral("layer_mode"));
}

void HttpServerThread::mountWebApp(const std::string &path, const QString &folder) {
    // The built web app (pnpm build in web/<folder>), installed to data/web/<folder>.
    const std::string webRoot = QDir(QStringLiteral("./data/web/") + folder).absolutePath().toStdString();
    const bool webInstalled = svr.set_mount_point(path, webRoot);
    const std::string name = folder.toStdString();
    // Reached when no file matched.
    svr.Get(path + "(/.*)?", [path, webInstalled, webRoot, name](const httplib::Request &req, httplib::Response &res) {
        if (req.path == path) {
            res.set_redirect(path + "/");
            return;
        }
        res.status = 404;
        res.set_content(webInstalled ? "Not found" : "The web view is not installed in " + webRoot
            + ". Build it with pnpm install && pnpm build in web/" + name + ".", "text/plain");
    });
}
#endif

void HttpServerThread::registerPost(const std::string &path, httplib::Server::Handler handler) {
    m_postHandlers[path] = handler;
    svr.Post(path, std::move(handler));
}

httplib::Server::Handler HttpServerThread::onPlayerThread(httplib::Server::Handler handler) {
    return [this, handler = std::move(handler)](const httplib::Request &req, httplib::Response &res) {
        // Control actions from TCP, and handlers that call another one, are already there.
        if (QThread::currentThread() == thread()) {
            handler(req, res);
            return;
        }
        // After a timeout, req and res are gone when the player thread gets to the call.
        struct Call {
            httplib::Request request;
            httplib::Response response;
            std::atomic_bool expired = false;
        };
        const auto call = std::make_shared<Call>();
        call->request.method = req.method;
        call->request.path = req.path;
        call->request.params = req.params;
        const auto done = runOnThreadOf<bool>(this, [handler, call]() {
            if (call->expired)
                return false;
            // An exception must not reach the Qt event loop, which would end C-Play.
            try {
                handler(call->request, call->response);
            } catch (const std::exception &e) {
                qWarning("HTTP request %s failed: %s", call->request.path.c_str(), e.what());
                call->response.status = 500;
                call->response.set_content("Internal error", "text/plain");
            }
            return true;
        }, 5000, &m_stopping);
        if (!done) {
            call->expired = true;
            res.status = 503;
            res.set_content("C-Play did not respond", "text/plain");
            return;
        }
        res.status = call->response.status;
        res.body = std::move(call->response.body);
        for (const auto &[name, value] : call->response.headers) {
            res.headers.erase(name);
            res.set_header(name, value);
        }
    };
}

bool HttpServerThread::readIndex(const httplib::Request &req, httplib::Response &res, int minimum, std::function<int()> countItems, int &index) {
    const auto count = runOnThreadOf<int>(this, std::move(countItems), 5000, &m_stopping);
    if (!count) {
        res.status = 503;
        res.set_content("C-Play did not respond", "text/plain");
        return false;
    }
    if (!req.has_param("index") || !stringToInt(req.get_param_value("index"), index) || index < minimum || index >= *count) {
        badRequest(res, "Missing or invalid index");
        return false;
    }
    return true;
}

QJsonObject HttpServerThread::executeControlAction(const QString &path, const QJsonObject &parameters) {
    const auto it = m_postHandlers.find(path.toStdString());
    if (it == m_postHandlers.end() || !m_mpv || !m_slidesModel)
        return {{QStringLiteral("accepted"), false}, {QStringLiteral("message"), tr("Player action unavailable")}};
    httplib::Request request;
    request.method = "POST";
    request.path = path.toStdString();
    for (auto p = parameters.begin(); p != parameters.end(); ++p) {
        const auto value = p.value();
        const auto text = value.isDouble() ? QString::number(value.toDouble(), 'g', 17) : value.toString();
        request.params.emplace(p.key().toStdString(), text.toStdString());
    }
    httplib::Response response;
    it->second(request, response);
    const int status = response.status < 0 ? 200 : response.status;
    return {{QStringLiteral("accepted"), status >= 200 && status < 300},
        {QStringLiteral("status"), status}, {QStringLiteral("message"), QString::fromStdString(response.body)}};
}

void HttpServerThread::terminate() {
    m_stopping = true;
    if (m_eventFeed) m_eventFeed->stop();
    {
        QMutexLocker lock(&mutex);
        abort = true;
        runServer = false;
    }
    svr.stop();
}

void HttpServerThread::run() {
    mutex.lock();
    if (abort) {
        svr.stop();
        abort = false;
        runServer = false;
    }
    mutex.unlock();

    if (runServer && !svr.listen("0.0.0.0", portServer))
        qWarning() << "The web API could not listen on port" << portServer << "- is another program using it?";
}

const std::string HttpServerThread::getAudioTracksItems(std::string charsPerItemStr, std::string removeLoadedFilePrefixStr) {
    if (m_mpv) {
        int removeLoadedFilePrefix = 0;
        std::string prefixToRemove = "";
        if (stringToInt(removeLoadedFilePrefixStr, removeLoadedFilePrefix)) {
            if (removeLoadedFilePrefix == 1)
                prefixToRemove = m_mpv->getProperty(QStringLiteral("filename")).toString().toStdString();
        }
        int charsPerItem = 0;
        if (stringToInt(charsPerItemStr, charsPerItem))
            return m_mpv->audioTracksModel()->getListAsFormattedString(prefixToRemove, charsPerItem);
        else
            return m_mpv->audioTracksModel()->getListAsFormattedString(prefixToRemove);
    } else
        return "";
}

const std::string HttpServerThread::getPlayListItems(std::string charsPerItemStr) {
    if (m_mpv) {
        int charsPerItem = 0;
        if (stringToInt(charsPerItemStr, charsPerItem))
            return m_mpv->getPlayListModel()->getListAsFormattedString(charsPerItem);
        else
            return m_mpv->getPlayListModel()->getListAsFormattedString();
    } else
        return "";
}

const std::string HttpServerThread::getSectionsItems(std::string charsPerItemStr) {
    if (m_mpv) {
        int charsPerItem = 0;
        if (stringToInt(charsPerItemStr, charsPerItem))
            return m_mpv->getPlaySectionsModel()->getSectionsAsFormattedString(charsPerItem);
        else
            return m_mpv->getPlaySectionsModel()->getSectionsAsFormattedString();
    } else
        return "";
}

const std::string HttpServerThread::getSlideItems(std::string charsPerItemStr) {
    if (m_slidesModel) {
        int charsPerItem = 0;
        if (stringToInt(charsPerItemStr, charsPerItem))
            return m_slidesModel->getSlidesAsFormattedString(charsPerItem);
        else
            return m_slidesModel->getSlidesAsFormattedString();
    }
    else
        return "";
}

const std::string HttpServerThread::getLayerItems(std::string slideName, std::string charsPerItemStr) {
    if (m_slidesModel && !slideName.empty()) {
        LayersModel* lm = m_slidesModel->slide(slideName);
        if (!lm) {
            return "Could not find slide with name : " + slideName;
        }
        int charsPerItem = 0;
        if (stringToInt(charsPerItemStr, charsPerItem))
            return lm->getLayersAsFormattedString(charsPerItem);
        else
            return lm->getLayersAsFormattedString();
    }
    else
        return "";
}

const std::string HttpServerThread::getLayerItems(int slideIdx, std::string charsPerItemStr) {
    if (m_slidesModel) {
        LayersModel* lm = m_slidesModel->slide(slideIdx);
        if (!lm) {
            return "Could not find slide with idx : " + std::to_string(slideIdx);
        }
        int charsPerItem = 0;
        if (stringToInt(charsPerItemStr, charsPerItem))
            return lm->getLayersAsFormattedString(charsPerItem);
        else
            return lm->getLayersAsFormattedString();
    }
    else
        return "";
}

const std::string HttpServerThread::getPlaylingItemIndexFromAudioTracks() {
    if (m_mpv) {
        return std::to_string(m_mpv->audioId() - 1);
    }
    return "-1";
}

const std::string HttpServerThread::getPlaylingItemIndexFromPlaylist() {
    if (m_mpv) {
        return std::to_string(m_mpv->getPlayListModel()->getPlayingVideo());
    }
    return "-1";
}

const std::string HttpServerThread::getPlaylingItemIndexFromSections() {
    if (m_mpv) {
        return std::to_string(m_mpv->getPlaySectionsModel()->getPlayingSection());
    }
    return "-1";
}

const std::string HttpServerThread::getPlaylingItemIndexFromSlides() {
    if (m_slidesModel) {
        return std::to_string(m_slidesModel->selectedSlideIdx());
    }
    return "-1";
}

const std::string HttpServerThread::getLayerFromRequest(const httplib::Request& req, LayersModel*& lm, int& layerIdx, std::shared_ptr<BaseLayer>& resolvedLayer) {
    lm = nullptr;
    layerIdx = -1;
    resolvedLayer.reset();
    if (m_slidesModel) {
        if (req.has_param("layer_title")) {
            lm = m_slidesModel->masterSlide();
            if (req.has_param("slide_name")) {
                std::string slideNameStr = req.get_param_value("slide_name");
                lm = m_slidesModel->slide(slideNameStr);
                if (!lm) {
                    return "Could not find slide with name : " + slideNameStr;
                }
            }
            if (lm) {
                std::string layerTitleStr = req.get_param_value("layer_title");
                // layer_idx / layer_title address the slide's own layers, not references.
                layerIdx = lm->layerIdx(layerTitleStr);
                // Shared: the GUI thread may remove the layer while this request uses it.
                std::shared_ptr<BaseLayer> layer = lm->layerShared(layerIdx);
                if (!layer) {
                    return "Could not find layer with title: " + layerTitleStr;
                }
                resolvedLayer = layer;
            }
            else {
                return "Master slide missing";
            }
        }
        else if (req.has_param("layer_idx")) {
            lm = m_slidesModel->masterSlide();
            if (req.has_param("slide_idx")) {
                std::string slideIdx = req.get_param_value("slide_idx");
                int index;
                if (stringToInt(slideIdx, index)) {
                    lm = m_slidesModel->slide(index);
                    if (!lm) {
                        return "Could not find slide with idx : " + slideIdx;
                    }
                }
                else {
                    return "Could not interpret slide_idx as integer.";
                }
            }

            if (lm) {
                std::string layerIdxStr = req.get_param_value("layer_idx");
                if (stringToInt(layerIdxStr, layerIdx)) {
                    std::shared_ptr<BaseLayer> layer = lm->layerShared(layerIdx);
                    if (!layer) {
                        return "Could not find layer with idx : " + layerIdxStr;
                    }
                    resolvedLayer = layer;
                }
                else {
                    return "Could not interpret layer_idx as integer.";
                }
            }
            else {
                return "Master slide missing";
            }
        }
        else {
            return "Missing layer title or index parameter";
        }

        // Resolve sublayer if requested
        if (resolvedLayer && resolvedLayer->hasSubLayers()) {
            const auto subLayers = resolvedLayer->getSubLayers();
            if (req.has_param("sub_layer_title")) {
                std::string subTitle = req.get_param_value("sub_layer_title");
                bool found = false;
                for (auto& sub : subLayers) {
                    if (sub && sub->title() == subTitle) {
                        resolvedLayer = sub;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    return "Could not find sub-layer with title: " + subTitle;
                }
            }
            else if (req.has_param("sub_layer_idx")) {
                int subIdx = -1;
                std::string subIdxStr = req.get_param_value("sub_layer_idx");
                if (stringToInt(subIdxStr, subIdx)) {
                    if (subIdx >= 0 && subIdx < static_cast<int>(subLayers.size())) {
                        resolvedLayer = subLayers[subIdx];
                    }
                    else {
                        return "Sub-layer index out of bounds: " + subIdxStr;
                    }
                }
                else {
                    return "Could not interpret sub_layer_idx as integer.";
                }
            }
        }
        else if (req.has_param("sub_layer_title") || req.has_param("sub_layer_idx")) {
            return "Layer has no sub-layers";
        }

        if (resolvedLayer) {
            return "Found layer: " + resolvedLayer->title();
        }
        return "Missing layer title or index parameter";
    }
    else {
        return "No slides model found";
    }
}

void HttpServerThread::setMpv(MpvObject *mpv) {
    if (m_mpv == mpv) {
        return;
    }
    m_mpv = mpv;
}

void HttpServerThread::setSlidesModel(SlidesModel* sm) {
    if (m_slidesModel == sm) {
        return;
    }
    m_slidesModel = sm;
}
