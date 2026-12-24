import QtQuick
import QtQuick.Controls.Basic

ToolTip {
    id: root

    delay: 500
    padding: 7
    leftPadding: 11
    rightPadding: 11
    contentItem: Label {
        text: root.text
        font.pixelSize: 12
    }
    background: Rectangle {
        color: Theme.popup
        radius: 8
        border.color: Theme.line
    }
}
