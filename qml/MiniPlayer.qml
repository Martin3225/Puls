import QtQuick
import Puls

// The strip at the bottom of a narrow window; opens the full player.
Rectangle {
    id: root

    property var song: App.details(Player.trackId)

    signal opened

    height: 66
    bottomLeftRadius: Theme.corner
    bottomRightRadius: Theme.corner
    color: Theme.dark ? "#e01c1d22" : "#e8ffffff"

    Connections {
        target: Player
        function onTrackChanged() {
            root.song = App.details(Player.trackId);
        }
    }
    MouseArea {
        anchors.fill: parent
        onClicked: root.opened()
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Thumb {
        id: thumb

        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 76
        cover: root.song.cover ?? ""
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 12
        anchors.right: buttons.left
        anchors.rightMargin: 8
        y: 14
        text: root.song.title ?? qsTr("Nic nehraje")
        font.weight: Font.Medium
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 12
        anchors.right: buttons.left
        anchors.rightMargin: 8
        y: 35
        text: root.song.artist ?? ""
        color: Theme.dim
        font.pixelSize: 13
    }
    Row {
        id: buttons

        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter

        IconButton {
            icon: Player.playing ? "pause" : "play"
            size: 44
            iconSize: 22
            tip: Player.playing ? qsTr("Pozastavit") : qsTr("Přehrát")
            onClicked: Player.toggle()
        }
        IconButton {
            icon: "next"
            size: 44
            tip: qsTr("Další")
            onClicked: Player.next()
        }
    }
}
