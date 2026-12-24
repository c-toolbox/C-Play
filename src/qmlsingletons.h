// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "application.h"
#include "configmodel.h"
#include "tcp/tcpcontrolclient.h"
#include "tcp/tcpcontrolserver.h"
#include "utils/multivideocomposer.h"
#include "telemetry/nodeshutdowncoordinator.h"
#include "telemetry/preshowcheck.h"
#include "audiosettings.h"
#include "gridsettings.h"
#include "imagesettings.h"
#include "loggingsettings.h"
#include "locationsettings.h"
#include "mousesettings.h"
#include "playbacksettings.h"
#include "playlistsettings.h"
#include "presentationsettings.h"
#include "streamsettings.h"
#include "subtitlesettings.h"
#include "tcpcontrolsettings.h"
#include "userinterfacesettings.h"

#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

struct MultiVideoComposerQml {
    Q_GADGET
    QML_FOREIGN(MultiVideoComposer)
    QML_NAMED_ELEMENT(MultiVideoComposerBackend)
};

struct TcpControlServerQml {
    Q_GADGET
    QML_FOREIGN(TcpControlServer)
    QML_NAMED_ELEMENT(TcpControlServer)
    QML_UNCREATABLE("Owned by TcpControlManager")
};

struct TcpControlClientQml {
    Q_GADGET
    QML_FOREIGN(TcpControlClient)
    QML_NAMED_ELEMENT(TcpControlClient)
    QML_UNCREATABLE("Owned by PlayerController")
};

struct TcpControlManagerQml {
    Q_GADGET
    QML_FOREIGN(TcpControlManager)
    QML_NAMED_ELEMENT(TcpControlManager)
    QML_UNCREATABLE("Owned by Application")
};

// Register the existing process-owned objects with the QML module. The generated
// type information is also used by qmllint and the QML compiler.
#define CPLAY_SINGLETON(Name, Type, Instance) \
    struct Name##Qml { \
        Q_GADGET \
        QML_FOREIGN(Type) \
        QML_NAMED_ELEMENT(Name) \
        QML_SINGLETON \
    public: \
        static Type *create(QQmlEngine *, QJSEngine *) { \
            auto *object = Instance; \
            QQmlEngine::setObjectOwnership(object, QQmlEngine::CppOwnership); \
            return object; \
        } \
    };

CPLAY_SINGLETON(CPlay, Application, &Application::instance())
CPLAY_SINGLETON(ConfigModel, ConfigModel, &ConfigModel::instance())
CPLAY_SINGLETON(NodeShutdown, NodeShutdownCoordinator, &NodeShutdownCoordinator::instance())
CPLAY_SINGLETON(PreShow, PreShowCheck, &PreShowCheck::instance())
CPLAY_SINGLETON(AudioSettings, AudioSettings, AudioSettings::self())
CPLAY_SINGLETON(GridSettings, GridSettings, GridSettings::self())
CPLAY_SINGLETON(ImageSettings, ImageSettings, ImageSettings::self())
CPLAY_SINGLETON(LoggingSettings, LoggingSettings, LoggingSettings::self())
CPLAY_SINGLETON(LocationSettings, LocationSettings, LocationSettings::self())
CPLAY_SINGLETON(MouseSettings, MouseSettings, MouseSettings::self())
CPLAY_SINGLETON(PlaybackSettings, PlaybackSettings, PlaybackSettings::self())
CPLAY_SINGLETON(PlaylistSettings, PlaylistSettings, PlaylistSettings::self())
CPLAY_SINGLETON(PresentationSettings, PresentationSettings, PresentationSettings::self())
CPLAY_SINGLETON(StreamSettings, StreamSettings, StreamSettings::self())
CPLAY_SINGLETON(SubtitleSettings, SubtitleSettings, SubtitleSettings::self())
CPLAY_SINGLETON(TcpControlSettings, TcpControlSettings, TcpControlSettings::self())
CPLAY_SINGLETON(UserInterfaceSettings, UserInterfaceSettings, UserInterfaceSettings::self())

#undef CPLAY_SINGLETON
