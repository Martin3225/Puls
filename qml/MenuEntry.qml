import QtQuick
import QtQuick.Controls.Basic

MenuItem {
    id: root

    property string iconName
    property string hint
    property bool danger: false
    property bool chosen: false

    implicitWidth: 270
    implicitHeight: visible ? 36 : 0
    leftPadding: 12
    rightPadding: 12
    font.pixelSize: 14

    contentItem: Item {
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: root.checkable ? (root.checked ? "check" : "") : root.iconName
            size: 17
            color: root.danger ? Theme.danger : Theme.dim
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            x: 30
            width: parent.width - 30 - hintLabel.width - 8
            text: root.text
            font: root.font
            color: root.danger ? Theme.danger : Theme.text
            opacity: root.enabled ? 1 : 0.4
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            name: "check"
            size: 16
            color: Theme.accent
            visible: root.chosen
        }
        Label {
            id: hintLabel

            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            text: root.hint
            color: Theme.faint
            font.pixelSize: 12
        }
    }
    arrow: Icon {
        x: root.width - width - 10
        anchors.verticalCenter: parent?.verticalCenter
        name: "forward"
        size: 14
        color: Theme.dim
        visible: root.subMenu
    }
    background: Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: 8
        color: Theme.hover
        visible: root.highlighted
    }
    indicator: null
}
