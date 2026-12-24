import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Asks before something that cannot be taken back.
Popup {
    id: root

    property string title
    property string text
    property string action

    signal accepted

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(440, parent.width - 40)
    padding: 24
    modal: true
    focus: true
    background: Rectangle {
        color: Theme.popup
        radius: 20
        border.color: Theme.line
    }
    Overlay.modal: Rectangle {
        radius: Theme.corner
        color: "#80000000"
    }
    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: 140
        }
    }
    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: 110
        }
    }
    onOpened: cancel.forceActiveFocus()

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: root.title
            font.pixelSize: 18
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: root.text
            color: Theme.dim
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.topMargin: 8
            Layout.alignment: Qt.AlignRight
            spacing: 8

            PillButton {
                id: cancel

                text: qsTr("Zrušit")
                onClicked: root.close()
            }
            PillButton {
                text: root.action
                danger: true
                onClicked: {
                    root.close();
                    root.accepted();
                }
            }
        }
    }
}
