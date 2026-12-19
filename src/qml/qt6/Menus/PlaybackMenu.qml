/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Controls
import org.ctoolbox.cplay

Menu {
    id: root

    required property Actions playerActions

    title: qsTr("&Playback")

    MenuItem {
        action: root.playerActions["playPauseAction"]
    }
    MenuItem {
        action: root.playerActions["stopRewindAction"]
    }
    MenuItem {
        action: root.playerActions["playNextAction"]
    }
    MenuItem {
        action: root.playerActions["playPreviousAction"]
    }
    MenuItem {
        action: root.playerActions["visibilityFadeUpAction"]
    }
    MenuItem {
        action: root.playerActions["visibilityFadeDownAction"]
    }
    MenuSeparator {
    }
    Menu {
        title: "Seek"

        MenuItem {
            action: root.playerActions["seekForwardSmallAction"]
        }
        MenuItem {
            action: root.playerActions["seekBackwardSmallAction"]
        }
        MenuSeparator {
        }
        MenuItem {
            action: root.playerActions["seekForwardMediumAction"]
        }
        MenuItem {
            action: root.playerActions["seekBackwardMediumAction"]
        }
        MenuSeparator {
        }
        MenuItem {
            action: root.playerActions["seekForwardBigAction"]
        }
        MenuItem {
            action: root.playerActions["seekBackwardBigAction"]
        }
    }
}
