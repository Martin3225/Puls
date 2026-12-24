import QtQuick

Item {
    id: root

    property string icon
    property string tip
    property string text
    property real size: 38
    property real iconSize: 20
    property color color: Theme.text
    property bool filled: false
    property bool checked: false
    property color fill: Theme.text
    readonly property alias hovered: mouse.containsMouse

    signal clicked

    width: text ? row.width + 26 : size
    height: size
    opacity: enabled ? 1 : 0.35
    Accessible.role: Accessible.Button
    Accessible.name: tip || text
    Accessible.onPressAction: root.clicked()

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.fill
        opacity: mouse.pressed ? 0.24 : mouse.containsMouse ? 0.16 : root.checked ? 0.13 : root.filled ? 0.09 : 0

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
            size: root.iconSize
            color: root.color
            visible: root.icon
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            color: root.color
            font.pixelSize: 14
            font.weight: Font.Medium
            visible: root.text
        }
    }

    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }

    Loader {
        active: root.tip && mouse.containsMouse
        sourceComponent: Tip {
            parent: root
            text: root.tip
            visible: mouse.containsMouse && !mouse.pressed
        }
    }
}
