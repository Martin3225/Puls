import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: root

    property string icon
    property bool clearable: false

    implicitHeight: 38
    leftPadding: icon ? 40 : 14
    rightPadding: clearable && text ? 38 : 14
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.text
    placeholderTextColor: Theme.faint
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentInk
    selectByMouse: true
    font.pixelSize: 14

    background: Rectangle {
        radius: Math.min(height / 2, 19)
        color: Theme.card
        border.width: root.activeFocus ? 2 : 1
        border.color: root.activeFocus ? Theme.accent : Theme.line
    }

    Icon {
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        name: root.icon
        size: 17
        color: Theme.dim
        visible: root.icon
    }
    IconButton {
        anchors.right: parent.right
        anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        size: 28
        iconSize: 14
        icon: "close"
        visible: root.clearable && root.text
        onClicked: root.clear()
    }
}
