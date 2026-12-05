// SPDX-License-Identifier: AGPL-3.0-only
import QtQuick 2.6
import Sailfish.Silica 1.0

// A call on a locked phone (ADR 0041): what the call's own window shows above the lock screen
// (bridge/callwindow.cpp), laid out like the call's page. Nothing but the call: who calls if
// that may be said (`callWindow.name`, empty behind the app lock and for a private chat), answer
// and decline, and for the answered call mute, loudspeaker and hang up. No way from here into
// the app: that is behind the phone's lock, and behind the app's own.
Rectangle {
    id: root

    readonly property string state: calls.state
    readonly property bool inCall: state !== "incoming" && state !== "ended" && state !== "idle"
    readonly property bool named: callWindow.name.length > 0
    // Seconds since the call connected, for the running time.
    property int seconds: 0

    color: Theme.overlayBackgroundColor

    function stateText() {
        switch (state) {
        case "incoming":
            //% "Incoming call"
            return qsTrId("threesea-la-call-incoming")
        case "connecting":
            //% "Connecting…"
            return qsTrId("threesea-la-call-connecting")
        case "active":
            return calls.interrupted
                    //% "Connection interrupted…"
                    ? qsTrId("threesea-la-call-interrupted")
                    : Math.floor(seconds / 60) + ":" + ("0" + (seconds % 60)).slice(-2)
        }
        return ""
    }

    Timer {
        running: root.state === "active"
        interval: 1000
        repeat: true
        triggeredOnStart: true
        onTriggered: root.seconds = Math.max(0, Math.floor((Date.now() - calls.activeSince) / 1000))
    }

    Column {
        y: Theme.itemSizeHuge
        width: parent.width
        spacing: Theme.paddingLarge

        Thumbnail {
            anchors.horizontalCenter: parent.horizontalCenter
            height: Math.round(Math.min(Screen.width, Screen.height) / 2.5)
            source: callWindow.picture
        }

        // Nobody to name: the state alone, in the name's place.
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraLarge
            color: Theme.highlightColor
            text: root.named ? callWindow.name : root.stateText()
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.paddingSmall

            Label {
                visible: root.named
                width: Math.min(implicitWidth, root.width - 2 * Theme.horizontalPageMargin)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeLarge
                color: Theme.secondaryHighlightColor
                text: root.stateText()
            }
            // The other side muted its microphone.
            Image {
                visible: calls.remoteMuted && root.state === "active"
                anchors.verticalCenter: parent.verticalCenter
                source: "image://theme/icon-m-mic-mute?" + Theme.secondaryHighlightColor
            }
        }
    }

    // Ringing: decline and answer side by side, as on the call's page.
    Row {
        visible: root.state === "incoming"
        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: parent.bottom
            bottomMargin: Theme.itemSizeHuge
        }
        spacing: Theme.itemSizeHuge

        IconButton {
            icon.source: "image://theme/icon-l-reject"
            onClicked: calls.reject()
        }
        IconButton {
            icon.source: "image://theme/icon-l-answer"
            onClicked: calls.accept()
        }
    }

    // Answered: mute, loudspeaker, hang up. The camera and the pictures of a video call are on
    // the call's page, behind the lock.
    Row {
        visible: root.inCall
        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: parent.bottom
            bottomMargin: Theme.itemSizeHuge
        }
        spacing: Theme.itemSizeLarge

        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            icon.source: "image://theme/icon-m-mic-mute"
            highlighted: down || calls.muted
            onClicked: calls.muted = !calls.muted
        }
        IconButton {
            visible: callRoute.available
            anchors.verticalCenter: parent.verticalCenter
            icon.source: "image://theme/icon-m-speaker"
            highlighted: down || callRoute.speaker
            onClicked: callRoute.speaker = !callRoute.speaker
        }
        IconButton {
            icon.source: "image://theme/icon-l-reject"
            onClicked: calls.hangUp()
        }
    }

    EarGuard {
        atEar: root.inCall && callRoute.earpiece
    }
}
