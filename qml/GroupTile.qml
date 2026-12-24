import QtQuick
import Puls

Item {
    id: root

    required property string key
    required property string name
    required property string parentName
    required property int songs
    required property list<string> covers

    signal opened(string key, string name)

    width: GridView.view?.cellWidth ?? 0
    height: GridView.view?.cellHeight ?? 0
    Accessible.role: Accessible.ListItem
    Accessible.name: name

    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: 16
        color: Theme.text
        opacity: mouse.containsMouse ? 0.08 : 0
    }
    Collage {
        id: pictures

        x: 10
        y: 10
        width: root.width - 20
        covers: root.covers
    }
    Label {
        id: title

        anchors.left: pictures.left
        anchors.right: pictures.right
        anchors.top: pictures.bottom
        anchors.topMargin: 8
        text: root.name
        font.weight: Font.Medium
        font.pixelSize: 14
    }
    Label {
        anchors.left: pictures.left
        anchors.right: pictures.right
        anchors.top: title.bottom
        anchors.topMargin: 2
        text: (root.parentName ? root.parentName + "  ·  " : "") + App.songs(root.songs)
        color: Theme.dim
        font.pixelSize: 13
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.opened(root.key, root.name)
    }
}
