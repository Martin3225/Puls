import QtQuick
import Puls

Item {
    id: root

    required property int index
    required property double trackId
    required property string title
    required property string artist
    required property string cover
    required property bool favorite
    readonly property bool current: trackId === Player.trackId
    property SongsView view
    readonly property bool marked: trackId === view?.marked

    width: GridView.view?.cellWidth ?? 0
    height: GridView.view?.cellHeight ?? 0
    Accessible.role: Accessible.ListItem
    Accessible.name: title + ", " + artist

    HoverHandler {
        id: hover
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: 16
        color: root.current ? Qt.alpha(Theme.accent, 0.16) : Qt.alpha(Theme.text, 0.08)
        border.width: root.marked ? 2 : 0
        border.color: Theme.accent
        visible: root.current || root.marked || hover.hovered
    }
    Thumb {
        id: thumb

        x: 10
        y: 10
        width: root.width - 20
        radius: 11
        cover: root.cover
    }
    Label {
        id: name

        anchors.left: thumb.left
        anchors.right: thumb.right
        anchors.top: thumb.bottom
        anchors.topMargin: 8
        text: root.title
        color: root.current ? Theme.accent : Theme.text
        font.weight: Font.Medium
        font.pixelSize: 14
    }
    Label {
        anchors.left: thumb.left
        anchors.right: thumb.right
        anchors.top: name.bottom
        anchors.topMargin: 2
        text: root.artist
        color: Theme.dim
        font.pixelSize: 13
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: event => {
            if (event.button === Qt.RightButton)
                root.view.menu.openAt(root.trackId, mouse, event.x, event.y);
            else
                root.view.activate(root.index, root.trackId);
        }
    }
    Rectangle {
        anchors.right: thumb.right
        anchors.bottom: thumb.bottom
        anchors.margins: 6
        width: 26
        height: 26
        radius: 13
        color: "#99000000"
        visible: root.current || root.favorite

        Icon {
            anchors.centerIn: parent
            name: root.current ? (Player.playing ? "wave" : "pause") : "heart-filled"
            size: 15
            color: "#ffffff"
        }
    }
    Loader {
        anchors.right: thumb.right
        anchors.top: thumb.top
        anchors.margins: 6
        active: hover.hovered
        sourceComponent: QuickActions {
            trackId: root.trackId
            menu: root.view.menu
        }
    }
}
