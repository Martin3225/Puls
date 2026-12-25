import QtQuick
import QtQuick.Layouts

// Keys and what they do; without anything else the ones that everybody uses.
GridLayout {
    id: root

    property var entries: [[qsTr("Space"), qsTr("Play or pause")], ["Ctrl + →  ←", qsTr("Next and previous song")], ["→  ←", qsTr("Move by 5 seconds")],
        ["Ctrl + ↑  ↓", qsTr("Volume")], ["Ctrl + Shift + C", qsTr("Copy the link to YouTube")], ["Ctrl + V", qsTr("Download the copied link")],
        ["Ctrl + E", qsTr("Edit metadata")], ["Ctrl + F", qsTr("Search")], ["F", qsTr("Visualisation")], ["E", qsTr("Equalizer and effects")],
        ["V", qsTr("Video of the song")], ["F11", qsTr("Full screen")], ["Ctrl + Q", qsTr("Quit")], ["F1", qsTr("All the shortcuts")]]

    Layout.fillWidth: true
    Layout.topMargin: 6
    Layout.bottomMargin: 6
    columns: width > 520 ? 2 : 1
    columnSpacing: 28
    rowSpacing: 9

    Repeater {
        model: root.entries

        RowLayout {
            id: shortcut

            required property var modelData

            Layout.fillWidth: true
            Layout.preferredWidth: 100
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: shortcut.modelData[1]
            }
            Label {
                text: shortcut.modelData[0]
                color: Theme.dim
                font.pixelSize: 13
            }
        }
    }
}
