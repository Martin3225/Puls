import QtQuick
import QtQuick.Layouts
import Puls

// One kind of differences between the phone and the computer, with the names on demand.
Rectangle {
    id: root

    required property var modelData
    property int decision: 0 // what to do with these files, 0 is always the harmless option
    property bool open: false
    readonly property int kind: modelData.kind
    readonly property bool gone: kind === PhoneSync.GoneHere || kind === PhoneSync.GoneThere

    signal decided(int decision)

    readonly property var words: {
        switch (kind) {
        case PhoneSync.ToPhone:
            return ["phone", qsTr("Do telefonu"), ""];
        case PhoneSync.ToComputer:
            return ["download", qsTr("Do počítače"), ""];
        case PhoneSync.ChangedHere:
            return ["edit", qsTr("Upravené v počítači"), qsTr("Nahradí starší verzi v telefonu")];
        case PhoneSync.ChangedThere:
            return ["edit", qsTr("Upravené v telefonu"), qsTr("Nahradí starší verzi v počítači, ta se přesune do koše")];
        case PhoneSync.MovedHere:
            return ["folder", qsTr("Přesunout v telefonu"), qsTr("V počítači už jsou v jiné složce nebo se jmenují jinak")];
        case PhoneSync.MovedThere:
            return ["folder", qsTr("Přesunout v počítači"), qsTr("V telefonu už jsou v jiné složce nebo se jmenují jinak")];
        case PhoneSync.GoneHere:
            return ["trash", qsTr("Zmizely z počítače"), qsTr("Naposledy byly na obou místech, teď už jen v telefonu")];
        case PhoneSync.GoneThere:
            return ["trash", qsTr("Zmizely z telefonu"), qsTr("Naposledy byly na obou místech, teď už jen v počítači")];
        case PhoneSync.Different:
            return ["warning", qsTr("Rozdílné verze"), qsTr("Na každé straně je jiná a nejde poznat, která je ta správná")];
        default:
            return ["warning", qsTr("Vynechané"), qsTr("Synchronizace je nechá, jak jsou")];
        }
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
            options: root.kind === PhoneSync.GoneHere ? [qsTr("Vrátit do počítače"), qsTr("Smazat i z telefonu")] : [qsTr("Vrátit do telefonu"), qsTr("Smazat i z počítače")]
            current: root.decision
            visible: root.gone
            onChosen: index => root.decided(index)
        }
        Picker {
            options: [
                {
                    text: qsTr("Nechat každou, jak je"),
                    value: PhoneSync.LeaveAlone
                },
                {
                    text: qsTr("Použít novější"),
                    value: PhoneSync.TakeNewer
                },
                {
                    text: qsTr("Použít tu z počítače"),
                    value: PhoneSync.TakeFromComputer
                },
                {
                    text: qsTr("Použít tu z telefonu"),
                    value: PhoneSync.TakeFromPhone
                }
            ]
            value: root.decision
            visible: root.kind === PhoneSync.Different
            onChosen: value => root.decided(value)
        }
        Label {
            Layout.fillWidth: true
            visible: root.open
            text: root.modelData.names.join("\n") + (root.modelData.files > root.modelData.names.length ? "\n" + qsTr("a další") : "")
            color: Theme.dim
            font.pixelSize: 13
            lineHeight: 1.35
            maximumLineCount: 800
            wrapMode: Text.Wrap
        }
    }
}
