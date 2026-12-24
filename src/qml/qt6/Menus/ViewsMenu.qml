/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import org.ctoolbox.cplay
import "../Components/WindowHelpers.js" as WindowHelpers

// The master view, the node windows, and the web views served by the HTTP server (presenter view,
// movie view, layer view, and the start page that links them). In the menu bar.
Menu {
    id: root

    required property Main hostWindow

    title: qsTr("&Views")

    MasterViewMenu {
        hostWindow: root.hostWindow
    }
    MenuItem {
        text: qsTr("Pre-show Check")
        icon.name: "checkbox"
        onTriggered: WindowHelpers.showWindow(root.hostWindow.preShowCheck)
    }
    Menu {
        title: qsTr("Node windows")
        icon.name: "window"

        MenuItem {
            action: root.hostWindow.playerActions.windowOpacityAction
            ToolTip {
                text: ConfigModel.nodeWindowTransparencySupported ?
                    "ON/OFF to have node windows visible." :
                    "Node window transparency/fading is unavailable: all node windows in the cluster configuration are fullscreen. Only windowed (non-fullscreen) node windows support fading."
            }
        }
        MenuItem {
            action: root.hostWindow.playerActions.windowOnTopAction
            ToolTip {
                text: ConfigModel.nodeWindowTransparencySupported ?
                    "ON/OFF to show C-Play node windows on top of other applications." :
                    "Node window on-top is unavailable: all node windows in the cluster configuration are fullscreen. Only windowed (non-fullscreen) node windows support the on-top feature."
            }
        }
        MenuSeparator {
            visible: CPlay.hasNdi
            height: visible ? implicitHeight : 0
        }
        MenuItem {
            checkable: true
            checked: root.hostWindow.showNdiOnNodes
            visible: CPlay.hasNdi
            enabled: CPlay.ndiSender.enabled
            height: visible ? implicitHeight : 0
            text: qsTr("Show the master NDI output on all nodes")
            ToolTip {
                text: "The nodes render the \"C-Play\" NDI stream from the master instead of their own layers. The NDI output has to be ON."
            }
            onTriggered: root.hostWindow.showNdiOnNodes = !root.hostWindow.showNdiOnNodes
        }
    }
    MenuSeparator {
        visible: CPlay.hasWebViews
        height: visible ? implicitHeight : 0
    }

    // The web views, only in builds with them (BUILD_CPLAY_WEB_VIEWS).
    Instantiator {
        id: webViews

        model: CPlay.hasWebViews ? [
            { view: "views", title: qsTr("Web views start page (links to all views)"), windowLoader: root.hostWindow.viewsLoader },
            { view: "presenter", title: qsTr("Presenter view (slides, notes)"), windowLoader: root.hostWindow.presenterLoader },
            { view: "movie", title: qsTr("Movie view (playlist, sections, cues)"), windowLoader: root.hostWindow.movieLoader },
            { view: "layerview", title: qsTr("Layer view (position, size, volume)"), windowLoader: root.hostWindow.layerLoader }
        ] : []
        delegate: CPlay.hasWebViews ? Qt.createComponent("WebViewMenu.qml") : null

        onObjectAdded: function(index, object) {
            const entry = webViews.model[index];
            object.view = entry.view;
            object.title = Qt.binding(() => object.isOpen ? qsTr("%1 - open").arg(entry.title) : entry.title);
            object.windowLoader = entry.windowLoader;
            root.addMenu(object);
        }
        onObjectRemoved: function(index, object) { root.removeMenu(object) }
    }
}
