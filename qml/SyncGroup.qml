import QtQuick
import QtQuick.Layouts
import Puls

// One kind of differences between the phone and the computer, with the songs on demand.
Rectangle {
    id: root

    required property var modelData
    required property var decisions // of the user about all kinds
    property bool open: false
    readonly property int kind: modelData.kind
    readonly property int choice: decisions[kind] ?? modelData.choice

    signal decided(string key, int choice) // without a key for all of them

    // Icon, title, note and what can be done, first of all what happens by itself.
    readonly property var words: {
        switch (kind) {
        case PhoneSync.ToPhone:
            return ["computer", qsTr("Only in the computer"), "", [[PhoneSync.ComputerIsRight, qsTr("Copy to the phone")], [PhoneSync.PhoneIsRight, qsTr("Delete from the computer")]]];
        case PhoneSync.ToComputer:
            return ["phone", qsTr("Only in the phone"), "", [[PhoneSync.PhoneIsRight, qsTr("Copy to the computer")], [PhoneSync.ComputerIsRight, qsTr("Delete from the phone")]]];
        case PhoneSync.ChangedHere:
            return ["edit", qsTr("Edited in the computer"), qsTr("They replace the older version in the phone"), []];
        case PhoneSync.ChangedThere:
            return ["edit", qsTr("Edited in the phone"), qsTr("They replace the older version in the computer, which goes to the trash"), []];
        case PhoneSync.MovedHere:
            return ["folder", qsTr("Moved in the computer"), qsTr("In the phone they are still where they were"), [[PhoneSync.ComputerIsRight, qsTr("Move in the phone too")], [PhoneSync.PhoneIsRight, qsTr("Move back in the computer")]]];
        case PhoneSync.MovedThere:
            return ["folder", qsTr("Moved in the phone"), qsTr("In the computer they are still where they were"), [[PhoneSync.PhoneIsRight, qsTr("Move in the computer too")], [PhoneSync.ComputerIsRight, qsTr("Move back in the phone")]]];
        case PhoneSync.Elsewhere:
            return ["folder", qsTr("In different places"), qsTr("The same songs, but in another folder. Which arrangement is right?"), [[PhoneSync.LeaveAlone, qsTr("Leave alone")], [PhoneSync.ComputerIsRight, qsTr("As in the computer")], [PhoneSync.PhoneIsRight, qsTr("As in the phone")]]];
        case PhoneSync.GoneHere:
            return ["trash", qsTr("Gone from the computer"), qsTr("Last time they were in both places, now only in the phone"), [[PhoneSync.PhoneIsRight, qsTr("Return to the computer")], [PhoneSync.ComputerIsRight, qsTr("Delete from the phone too")]]];
        case PhoneSync.GoneThere:
            return ["trash", qsTr("Gone from the phone"), qsTr("Last time they were in both places, now only in the computer"), [[PhoneSync.ComputerIsRight, qsTr("Return to the phone")], [PhoneSync.PhoneIsRight, qsTr("Delete from the computer too")]]];
        case PhoneSync.Different:
            return ["warning", qsTr("Different versions"), qsTr("Each side has another one and there is no telling which is right"), [[PhoneSync.LeaveAlone, qsTr("Leave both as they are")], [PhoneSync.NewerIsRight, qsTr("Use the newer one")], [PhoneSync.ComputerIsRight, qsTr("Use the one from the computer")], [PhoneSync.PhoneIsRight, qsTr("Use the one from the phone")]]];
        default:
            return ["warning", qsTr("Left out"), qsTr("Synchronisation leaves them as they are"), []];
        }
    }
    readonly property var options: words[3].map(([value, text]) => ({
                value,
                text
            }))

    function placeOf(choice: int): int {
        return options.findIndex(option => option.value === choice);
    }

    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 24
    radius: 16
    color: Theme.card
    clip: true

    MouseArea {
        width: parent.width
        height: header.height + 24
        cursorShape: Qt.PointingHandCursor
        onClicked: root.open = !root.open
    }
    ColumnLayout {
        id: column

        x: 18
        y: 12
        width: parent.width - 36
        spacing: 10

        RowLayout {
            id: header

            Layout.fillWidth: true
            Layout.minimumHeight: 36
            spacing: 14

            Icon {
                name: root.words[0]
                size: 20
                color: Theme.dim
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: root.words[1]
                    font.weight: Font.Medium
                }
                Label {
                    Layout.fillWidth: true
                    text: root.words[2]
                    color: Theme.dim
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    visible: text
                }
            }
            Label {
                text: qsTr("%Ln file(s)", "", root.modelData.files) + (root.modelData.bytes > 0 ? " · " + App.size(root.modelData.bytes) : "")
                color: Theme.dim
                font.pixelSize: 13
            }
            Icon {
                name: root.open ? "up" : "down"
                size: 16
                color: Theme.dim
            }
        }
        Choice {
            options: root.options.map(option => option.text)
            current: root.placeOf(root.choice)
            visible: root.options.length > 0 && root.options.length < 4
            onChosen: index => root.decided("", root.options[index].value)
        }
        Picker {
            options: root.options
            value: root.choice
            visible: root.options.length > 3
            onChosen: value => root.decided("", value)
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Click a song to choose something else just for it")
            color: Theme.dim
            font.pixelSize: 13
            wrapMode: Text.Wrap
            visible: root.open && root.options.length > 0 && root.modelData.files > 1
        }
        Column {
            Layout.fillWidth: true
            visible: root.open

            Repeater {
                model: root.open ? root.modelData.names : []

                Rectangle {
                    id: song

                    required property int index
                    required property string modelData
                    readonly property string key: root.modelData.keys[index]
                    readonly property int choice: root.decisions[root.kind + ":" + key] ?? root.choice

                    x: -10
                    width: parent.width + 20
                    height: Math.max(name.height, own.height) + 8
                    radius: 8
                    color: mouse.containsMouse ? Theme.line : "transparent"

                    Label {
                        id: name

                        x: 10
                        y: 4
                        width: parent.width - 20 - (own.visible ? own.width + 14 : 0)
                        text: song.modelData
                        color: Theme.dim
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                    Label {
                        id: own

                        x: parent.width - width - 10
                        y: 4
                        text: root.options[root.placeOf(song.choice)]?.text ?? ""
                        color: Theme.accent
                        font.pixelSize: 13
                        visible: song.choice !== root.choice
                    }
                    MouseArea {
                        id: mouse

                        anchors.fill: parent
                        enabled: root.options.length > 0
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.decided(song.key, root.options[(root.placeOf(song.choice) + 1) % root.options.length].value)
                    }
                }
            }
        }
        Label {
            text: root.options.length > 0 ? qsTr("and more, the common choice applies to those") : qsTr("and more")
            color: Theme.dim
            font.pixelSize: 13
            visible: root.open && root.modelData.files > root.modelData.names.length
        }
    }
}
