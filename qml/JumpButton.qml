import QtQuick
import QtQuick.Effects
import Puls

// Leads to the song that plays when it is out of sight. Shows up only while the mouse is over the list.
Item {
    id: root

    property Flickable flick
    property int row: -1 // of the song, -1 when the list does not have it
    property int columns: 1
    property real rowHeight: 62
    property real inset: 0 // what covers the top of the list
    property bool wanted: true
    readonly property real place: Math.floor(row / columns) * rowHeight
    readonly property real offset: flick ? place + flick.originY - flick.contentY : 0
    readonly property int direction: !flick || row < 0 ? 0 : offset + rowHeight * 0.6 < inset ? -1 : offset + rowHeight * 0.4 > flick.height ? 1 : 0
    property int lastDirection: 1

    signal clicked

    onDirectionChanged: {
        if (direction !== 0)
            lastDirection = direction;
    }

    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.margins: 20
    width: 44
    height: 44
    opacity: direction !== 0 && wanted ? 1 : 0
    visible: opacity > 0

    Behavior on opacity {
        NumberAnimation {
            duration: Theme.normal
        }
    }

    RectangularShadow {
        anchors.fill: parent
        anchors.topMargin: 4
        radius: 22
        blur: 18
        color: "#50000000"
    }
    Rectangle {
        anchors.fill: parent
        radius: 22
        color: Theme.popup
        border.color: Theme.line
    }
    IconButton {
        anchors.fill: parent
        icon: root.lastDirection < 0 ? "up" : "down"
        color: Theme.accent
        tip: qsTr("Go to the song that is playing")
        onClicked: root.clicked()
    }
}
