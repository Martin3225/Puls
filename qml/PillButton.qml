import QtQuick

// A button with a text. `strong` is for the one main action of a page.
Item {
    id: root

    property string text
    property string icon
    property bool strong: false
    property bool danger: false

    signal clicked

    implicitWidth: row.width + 32
    implicitHeight: 36
    opacity: enabled ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: root.clicked()

    readonly property color ink: strong ? Theme.accentInk : danger ? Theme.danger : Theme.text

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.strong ? Theme.accent : Theme.card
        border.width: root.strong ? 0 : 1
        border.color: Theme.line
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.strong ? "white" : Theme.text
        opacity: mouse.pressed ? 0.2 : mouse.containsMouse ? 0.1 : 0

        Behavior on opacity {
            NumberAnimation {
                duration: Theme.quick
            }
        }
    }
    Row {
        id: row

        anchors.centerIn: parent
        spacing: 8

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: root.icon
            size: 17
            color: root.ink
            visible: root.icon
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            color: root.ink
            font.pixelSize: 14
            font.weight: Font.Medium
        }
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
