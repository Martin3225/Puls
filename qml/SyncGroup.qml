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
            return ["computer", qsTr("Jen v počítači"), "", [[PhoneSync.ComputerIsRight, qsTr("Zkopírovat do telefonu")], [PhoneSync.PhoneIsRight, qsTr("Smazat z počítače")]]];
        case PhoneSync.ToComputer:
            return ["phone", qsTr("Jen v telefonu"), "", [[PhoneSync.PhoneIsRight, qsTr("Zkopírovat do počítače")], [PhoneSync.ComputerIsRight, qsTr("Smazat z telefonu")]]];
        case PhoneSync.ChangedHere:
            return ["edit", qsTr("Upravené v počítači"), qsTr("Nahradí starší verzi v telefonu"), []];
        case PhoneSync.ChangedThere:
            return ["edit", qsTr("Upravené v telefonu"), qsTr("Nahradí starší verzi v počítači, ta se přesune do koše"), []];
        case PhoneSync.MovedHere:
            return ["folder", qsTr("Přesunuté v počítači"), qsTr("V telefonu jsou pořád tam, kde byly"), [[PhoneSync.ComputerIsRight, qsTr("Přesunout i v telefonu")], [PhoneSync.PhoneIsRight, qsTr("Vrátit v počítači")]]];
        case PhoneSync.MovedThere:
            return ["folder", qsTr("Přesunuté v telefonu"), qsTr("V počítači jsou pořád tam, kde byly"), [[PhoneSync.PhoneIsRight, qsTr("Přesunout i v počítači")], [PhoneSync.ComputerIsRight, qsTr("Vrátit v telefonu")]]];
        case PhoneSync.Elsewhere:
            return ["folder", qsTr("Každý je má jinde"), qsTr("Stejné skladby, ale v jiné složce. Které uspořádání je správné?"), [[PhoneSync.LeaveAlone, qsTr("Nechat")], [PhoneSync.ComputerIsRight, qsTr("Podle počítače")], [PhoneSync.PhoneIsRight, qsTr("Podle telefonu")]]];
        case PhoneSync.GoneHere:
            return ["trash", qsTr("Zmizely z počítače"), qsTr("Naposledy byly na obou místech, teď už jen v telefonu"), [[PhoneSync.PhoneIsRight, qsTr("Vrátit do počítače")], [PhoneSync.ComputerIsRight, qsTr("Smazat i z telefonu")]]];
        case PhoneSync.GoneThere:
            return ["trash", qsTr("Zmizely z telefonu"), qsTr("Naposledy byly na obou místech, teď už jen v počítači"), [[PhoneSync.ComputerIsRight, qsTr("Vrátit do telefonu")], [PhoneSync.PhoneIsRight, qsTr("Smazat i z počítače")]]];
        case PhoneSync.Different:
            return ["warning", qsTr("Rozdílné verze"), qsTr("Na každé straně je jiná a nejde poznat, která je ta správná"), [[PhoneSync.LeaveAlone, qsTr("Nechat každou, jak je")], [PhoneSync.NewerIsRight, qsTr("Použít novější")], [PhoneSync.ComputerIsRight, qsTr("Použít tu z počítače")], [PhoneSync.PhoneIsRight, qsTr("Použít tu z telefonu")]]];
        default:
            return ["warning", qsTr("Vynechané"), qsTr("Synchronizace je nechá, jak jsou"), []];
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
                text: App.plural(root.modelData.files, qsTr("soubor"), qsTr("soubory"), qsTr("souborů")) + (root.modelData.bytes > 0 ? " · " + App.size(root.modelData.bytes) : "")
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
            text: qsTr("Kliknutím na skladbu vybereš něco jiného jen pro ni")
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
            text: root.options.length > 0 ? qsTr("a další, pro ty platí společná volba") : qsTr("a další")
            color: Theme.dim
            font.pixelSize: 13
            visible: root.open && root.modelData.files > root.modelData.names.length
        }
    }
}
