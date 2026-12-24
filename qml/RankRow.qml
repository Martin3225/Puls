import QtQuick
import QtQuick.Layouts
import Puls

// One line of a list of the most played.
Item {
    id: root

    required property int index
    required property var modelData
    property bool artists: false

    signal activated
    signal menuRequested(Item item, real x, real y)

    Layout.fillWidth: true
    implicitHeight: 54
    Accessible.role: Accessible.ListItem
    Accessible.name: (artists ? modelData.artist : modelData.title + ", " + modelData.artist) + ", " + plays.text

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: -8
        anchors.rightMargin: -8
        radius: 10
        color: Theme.text
        opacity: mouse.containsMouse ? 0.08 : 0
    }
    Label {
        id: rank

        width: 26
        anchors.verticalCenter: parent.verticalCenter
        text: root.index + 1
        color: Theme.dim
        horizontalAlignment: Text.AlignRight
        font.features: {
            "tnum": 1
        }
    }
    Thumb {
        id: thumb

        x: 40
        anchors.verticalCenter: parent.verticalCenter
        width: 72
        cover: root.modelData.cover ?? ""
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: plays.left
        anchors.rightMargin: 12
        y: root.artists ? 12 : 5
        text: root.artists ? root.modelData.artist : root.modelData.title
        font.weight: Font.Medium
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: plays.left
        anchors.rightMargin: 12
        y: 25
        text: root.modelData.artist ?? ""
        color: Theme.dim
        font.pixelSize: 13
        visible: !root.artists
    }
    Rectangle {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        y: root.artists ? 36 : 45
        width: Math.max(4, (plays.x - 12 - x) * root.modelData.share)
        height: 4
        radius: 2
        color: Theme.accent
    }
    Label {
        id: plays

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("%1×").arg(root.modelData.plays)
        font.weight: Font.Medium
        font.features: {
            "tnum": 1
        }
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: event => {
            if (event.button === Qt.RightButton)
                root.menuRequested(mouse, event.x, event.y);
            else
                root.activated();
        }
    }
}
