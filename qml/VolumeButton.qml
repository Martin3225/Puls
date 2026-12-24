import QtQuick
import QtQuick.Controls.Basic
import Puls

IconButton {
    id: root

    property real before: 0.5

    icon: Settings.volume === 0 ? "mute" : Settings.volume < 0.5 ? "volume-low" : "volume"
    tip: popup.visible ? "" : qsTr("Hlasitost %1 %").arg(Math.round(Settings.volume * 100))
    onClicked: popup.visible ? popup.close() : popup.open()

    WheelHandler {
        onWheel: event => Settings.volume = Math.max(0, Math.min(1, Math.round(Settings.volume * 20 + Math.sign(event.angleDelta.y)) / 20))
    }

    Popup {
        id: popup

        x: (root.width - width) / 2
        y: -height - 8
        width: 216
        height: 52
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        background: Rectangle {
            color: Theme.popup
            radius: height / 2
            border.color: Theme.line
        }
        contentItem: Item {
            IconButton {
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                icon: root.icon
                onClicked: {
                    if (Settings.volume > 0) {
                        root.before = Settings.volume;
                        Settings.volume = 0;
                    } else {
                        Settings.volume = root.before;
                    }
                }
            }
            SeekBar {
                x: 52
                width: parent.width - 74
                anchors.verticalCenter: parent.verticalCenter
                value: Settings.volume
                wheelStep: 0.05
                onPreviewChanged: {
                    if (dragging)
                        Settings.volume = preview;
                }
                onStepped: delta => Settings.volume = Math.max(0, Math.min(1, Settings.volume + delta))
            }
        }
    }
}
