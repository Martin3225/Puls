import QtQuick
import Puls

// Short messages at the bottom of the window.
Item {
    id: root

    property real lift: 0

    Connections {
        target: App
        function onToast(text) {
            message.text = text;
            bubble.shown = true;
            timer.restart();
        }
    }
    Timer {
        id: timer
        interval: 3200
        onTriggered: bubble.shown = false
    }
    Rectangle {
        id: bubble

        property bool shown: false

        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - height - (shown ? 28 : 8) - root.lift
        width: Math.min(parent.width - 40, message.implicitWidth + 40)
        height: message.height + 22
        radius: Math.min(22, height / 2)
        color: Theme.popup
        border.color: Theme.line
        opacity: shown ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation {
                duration: Theme.normal
            }
        }
        Behavior on y {
            NumberAnimation {
                duration: Theme.normal
                easing.type: Easing.OutCubic
            }
        }

        Label {
            id: message

            anchors.centerIn: parent
            width: Math.min(implicitWidth, root.width - 80)
            wrapMode: Text.Wrap
            maximumLineCount: 4
            horizontalAlignment: Text.AlignHCenter
        }
    }
}
