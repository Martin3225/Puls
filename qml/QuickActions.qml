import QtQuick
import Puls

// Shown over a cover under the mouse.
Rectangle {
    id: root

    required property double trackId
    required property SongMenu menu

    width: row.width + 6
    height: 34
    radius: 17
    color: "#b3000000"

    Row {
        id: row

        anchors.centerIn: parent

        IconButton {
            icon: "play-next"
            size: 30
            iconSize: 17
            color: "#ffffff"
            fill: "#ffffff"
            tip: qsTr("Zahrát jako další")
            onClicked: App.playNext(root.trackId)
        }
        IconButton {
            id: more

            icon: "more"
            size: 30
            iconSize: 17
            color: "#ffffff"
            fill: "#ffffff"
            tip: qsTr("Další možnosti")
            onClicked: root.menu.openFor(root.trackId, more)
        }
    }
}
