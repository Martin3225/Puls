import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// All that the keyboard can do.
Popup {
    id: root

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 24)
    height: Math.min(table.implicitHeight + 2 * padding, parent.height - 24)
    padding: 22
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

    component Heading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 8
        color: Theme.dim
        font.pixelSize: 13
        font.weight: Font.DemiBold
    }

    contentItem: Flickable {
        id: scroll

        contentHeight: table.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        clip: true
        ScrollBar.vertical: SlimScroll {}

        SmoothWheel {
            id: wheel

            flick: scroll
        }
        Shortcut {
            sequences: ["F1", "?"]
            enabled: root.visible // otherwise it would compete with the one that opens it
            onActivated: root.close()
        }
        Shortcut {
            sequences: ["Down", "PgDown"]
            enabled: root.visible
            onActivated: wheel.glideTo(scroll.contentY + 200)
        }
        Shortcut {
            sequences: ["Up", "PgUp"]
            enabled: root.visible
            onActivated: wheel.glideTo(scroll.contentY - 200)
        }
        ColumnLayout {
            id: table

            width: parent.width - (scroll.contentHeight > scroll.height ? 12 : 0) // beside the scroll bar
            spacing: 4

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Keyboard shortcuts")
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                IconButton {
                    icon: "close"
                    size: 32
                    iconSize: 16
                    Accessible.name: qsTr("Close the shortcuts")
                    onClicked: root.close()
                }
            }
            ShortcutTable {}
            Heading {
                text: qsTr("Moving around")
            }
            ShortcutTable {
                entries: [["Ctrl + Tab", qsTr("Next tab, with Shift back")], ["Ctrl + 1 … 9", qsTr("One of the tabs")],
                    ["↓  ↑  →  ←", qsTr("Choose in a list")], ["Tab", qsTr("One by one, with Shift back")], ["PgDn  PgUp  Home  End", qsTr("Faster in a long list")],
                    ["Enter", qsTr("Play or open what is chosen")], ["Esc", qsTr("Back")], ["Ctrl + L", qsTr("The song that is playing")]]
            }
            Heading {
                text: qsTr("Songs and the queue")
            }
            ShortcutTable {
                entries: [["Ctrl + Enter", qsTr("Play the chosen song next")], ["Shift + F10", qsTr("Menu of the chosen song")],
                    ["Ctrl + D", qsTr("Favourite or not")], ["S", qsTr("Shuffle")], ["R", qsTr("Repeat")], ["Delete", qsTr("Remove from the queue")],
                    ["Alt + ↑  ↓", qsTr("Move in the queue")]]
            }
        }
    }
}
