import QtQuick
import QtQuick.Layouts
import Puls

// The same music in the phone.
ScrollPage {
    id: root

    property var decisions: ({}) // of the user, the way PhoneSync.start() takes them
    readonly property var outcome: PhoneSync.state === PhoneSync.Ready ? PhoneSync.outcome(decisions) : null
    readonly property bool copying: PhoneSync.state === PhoneSync.Working

    function files(count: int): string {
        return qsTr("%Ln file(s)", "", count);
    }
    // For one song, or for a whole kind with all its songs.
    function decide(kind: int, key: string, choice: int) {
        const one = kind + ":";
        const next = {};
        for (const known in decisions) {
            if (key || !known.startsWith(one))
                next[known] = decisions[known];
        }
        next[key ? one + key : kind] = choice;
        decisions = next;
    }
    // Asks about everything that cannot be taken back.
    function start() {
        const lines = [];
        if (outcome.deletedInPhone > 0)
            lines.push(qsTr("%1 will be deleted from the phone. This cannot be undone.").arg(files(outcome.deletedInPhone)));
        if (outcome.deletedHere > 0)
            lines.push(qsTr("%1 will go from the computer to the trash.").arg(files(outcome.deletedHere)));
        if (outcome.replacedInPhone > 0)
            lines.push(qsTr("%1 in the phone will be replaced by the version from the computer. This cannot be undone.").arg(files(outcome.replacedInPhone)));
        if (lines.length === 0) {
            go();
            return;
        }
        const deletes = outcome.deletedInPhone + outcome.deletedHere > 0;
        question.title = deletes ? qsTr("Really delete?") : qsTr("Really replace?");
        question.action = deletes ? qsTr("Delete and synchronise") : qsTr("Replace and synchronise");
        question.text = lines.join("\n");
        question.open();
    }
    function go() {
        PhoneSync.start(decisions);
    }

    Connections {
        target: PhoneSync

        function onPlanChanged() {
            root.decisions = {};
            question.close();
        }
    }
    Binding {
        target: PhoneSync
        property: "active"
        value: root.visible && App.visible
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: status.implicitHeight + 36
        radius: 16
        color: Theme.card

        ColumnLayout {
            id: status

            x: 18
            y: 18
            width: parent.width - 36
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Icon {
                    name: "phone"
                    size: 30
                    color: PhoneSync.reachable ? Theme.accent : Theme.faint
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: PhoneSync.phoneName || qsTr("No phone")
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.fillWidth: true
                        color: Theme.dim
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                        text: {
                            switch (PhoneSync.state) {
                            case PhoneSync.Connecting:
                                return qsTr("Connecting to the files in the phone…");
                            case PhoneSync.Comparing:
                                return qsTr("Comparing the phone with the computer…");
                            case PhoneSync.Working:
                                return PhoneSync.stopping ? qsTr("Stopping…") : PhoneSync.current || qsTr("Preparing…");
                            case PhoneSync.Checking:
                                return qsTr("Checking the result…");
                            case PhoneSync.Ready:
                                return PhoneSync.files + PhoneSync.undecided === 0 ? qsTr("The same on both sides: %1").arg(root.files(PhoneSync.alike))
                                                                                   : qsTr("Different: %1, %2").arg(root.files(PhoneSync.files + PhoneSync.undecided)).arg(App.size(PhoneSync.bytes));
                            }
                            if (!PhoneSync.phoneId)
                                return PhoneSync.phones.length > 0 ? qsTr("Choose below which phone to synchronise") : qsTr("Pair a phone in KDE Connect");
                            return PhoneSync.reachable ? qsTr("Connected") : qsTr("Out of reach. Turn on KDE Connect in it on the same network.");
                        }
                    }
                }
                PillButton {
                    text: qsTr("Search")
                    icon: "refresh"
                    visible: !PhoneSync.busy && !PhoneSync.reachable
                    onClicked: PhoneSync.search()
                }
                PillButton {
                    text: PhoneSync.state === PhoneSync.Ready ? qsTr("Compare again") : qsTr("Compare")
                    strong: PhoneSync.state === PhoneSync.Idle
                    visible: !PhoneSync.busy && PhoneSync.reachable
                    onClicked: PhoneSync.compare()
                }
                PillButton {
                    text: qsTr("Stop")
                    visible: PhoneSync.busy && PhoneSync.state !== PhoneSync.Checking && !PhoneSync.stopping
                    onClicked: PhoneSync.stop()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 6
                radius: 3
                color: Theme.line
                visible: root.copying

                Rectangle {
                    width: Math.max(height, parent.width * PhoneSync.progress)
                    height: parent.height
                    radius: 3
                    color: Theme.accent

                    Behavior on width {
                        NumberAnimation {
                            duration: 250
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: root.copying
                text: qsTr("%1%").arg(Math.floor(PhoneSync.progress * 100)) + (PhoneSync.speed > 0 ? " · " + qsTr("%1 per second").arg(App.size(PhoneSync.speed)) : "")
                color: Theme.dim
                font.pixelSize: 13
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: PhoneSync.message

                Icon {
                    Layout.alignment: Qt.AlignTop
                    name: PhoneSync.failed ? "warning" : "check"
                    size: 18
                    color: PhoneSync.failed ? Theme.danger : Theme.accent
                }
                Label {
                    Layout.fillWidth: true
                    text: PhoneSync.message
                    wrapMode: Text.Wrap
                }
                PillButton {
                    text: qsTr("Create the folder")
                    visible: PhoneSync.folderMissing && PhoneSync.reachable
                    onClicked: PhoneSync.createFolder()
                }
            }
            // Above the lists, so that it does not run away when they are opened.
            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: root.outcome?.files > 0

                PillButton {
                    text: qsTr("Synchronise")
                    icon: "sync"
                    strong: true
                    onClicked: root.start()
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Nothing is deleted until you choose and confirm it")
                    color: Theme.dim
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Repeater {
        model: PhoneSync.state === PhoneSync.Ready ? PhoneSync.groups : []

        SyncGroup {
            id: group

            decisions: root.decisions
            onDecided: (key, choice) => root.decide(group.kind, key, choice)
        }
    }
    Section {
        title: qsTr("Synchronisation settings")

        SettingRow {
            title: qsTr("Folder in the phone")
            note: qsTr("The path inside the storage of the phone")

            TextBox {
                width: 220
                text: Settings.phoneFolder
                placeholderText: PhoneSync.usualFolder
                enabled: !PhoneSync.busy
                onEditingFinished: Settings.phoneFolder = text.trim()
            }
        }
        SettingRow {
            title: qsTr("Storage in the phone")
            visible: PhoneSync.storages.length > 1

            Picker {
                enabled: !PhoneSync.busy
                options: PhoneSync.storages.map(storage => ({
                            text: storage.name,
                            value: storage.path
                        }))
                value: Settings.phoneStorage
                onChosen: value => Settings.phoneStorage = value
            }
        }
        SettingRow {
            title: qsTr("Phone")
            visible: PhoneSync.phones.length > 1 || (PhoneSync.phones.length > 0 && !PhoneSync.phoneId)

            Picker {
                enabled: !PhoneSync.busy
                none: qsTr("Choose")
                options: PhoneSync.phones.map(phone => ({
                            text: phone.name,
                            value: phone.id
                        }))
                value: PhoneSync.phoneId
                onChosen: value => Settings.phone = value
            }
        }
    }

    ConfirmDialog {
        id: question

        onAccepted: root.go()
    }
}
