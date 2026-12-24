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
        return App.plural(count, qsTr("soubor"), qsTr("soubory"), qsTr("souborů"));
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
            lines.push(qsTr("Z telefonu zmizí %1. Vrátit to nepůjde.").arg(files(outcome.deletedInPhone)));
        if (outcome.deletedHere > 0)
            lines.push(qsTr("Z počítače do koše: %1.").arg(files(outcome.deletedHere)));
        if (outcome.replacedInPhone > 0)
            lines.push(qsTr("V telefonu se přepíše verzí z počítače: %1. Vrátit to nepůjde.").arg(files(outcome.replacedInPhone)));
        if (lines.length === 0) {
            go();
            return;
        }
        const deletes = outcome.deletedInPhone + outcome.deletedHere > 0;
        question.title = deletes ? qsTr("Opravdu smazat?") : qsTr("Opravdu přepsat?");
        question.action = deletes ? qsTr("Smazat a synchronizovat") : qsTr("Přepsat a synchronizovat");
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
                        text: PhoneSync.phoneName || qsTr("Žádný telefon")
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
                                return qsTr("Připojuju se k souborům v telefonu…");
                            case PhoneSync.Comparing:
                                return qsTr("Porovnávám telefon s počítačem…");
                            case PhoneSync.Working:
                                return PhoneSync.stopping ? qsTr("Zastavuju…") : PhoneSync.current || qsTr("Připravuju…");
                            case PhoneSync.Checking:
                                return qsTr("Kontroluju výsledek…");
                            case PhoneSync.Ready:
                                return PhoneSync.files + PhoneSync.undecided === 0 ? qsTr("Na obou stranách je stejných %1").arg(root.files(PhoneSync.alike))
                                                                                   : qsTr("Liší se %1, %2").arg(root.files(PhoneSync.files + PhoneSync.undecided)).arg(App.size(PhoneSync.bytes));
                            }
                            if (!PhoneSync.phoneId)
                                return PhoneSync.phones.length > 0 ? qsTr("Vyber níž, který telefon se má synchronizovat") : qsTr("Spáruj telefon v aplikaci KDE Connect");
                            return PhoneSync.reachable ? qsTr("Připojený") : qsTr("Není v dosahu. Zapni v něm KDE Connect na stejné síti.");
                        }
                    }
                }
                PillButton {
                    text: qsTr("Hledat")
                    icon: "refresh"
                    visible: !PhoneSync.busy && !PhoneSync.reachable
                    onClicked: PhoneSync.search()
                }
                PillButton {
                    text: PhoneSync.state === PhoneSync.Ready ? qsTr("Porovnat znovu") : qsTr("Porovnat")
                    strong: PhoneSync.state === PhoneSync.Idle
                    visible: !PhoneSync.busy && PhoneSync.reachable
                    onClicked: PhoneSync.compare()
                }
                PillButton {
                    text: qsTr("Zastavit")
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
                text: qsTr("%1 %").arg(Math.floor(PhoneSync.progress * 100)) + (PhoneSync.speed > 0 ? " · " + qsTr("%1 za sekundu").arg(App.size(PhoneSync.speed)) : "")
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
                    text: qsTr("Vytvořit složku")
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
                    text: qsTr("Synchronizovat")
                    icon: "sync"
                    strong: true
                    onClicked: root.start()
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Nic se nesmaže, dokud si to nevybereš a nepotvrdíš")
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
        title: qsTr("Nastavení synchronizace")

        SettingRow {
            title: qsTr("Složka v telefonu")
            note: qsTr("Cesta uvnitř úložiště telefonu")

            TextBox {
                width: 220
                text: Settings.phoneFolder
                placeholderText: PhoneSync.usualFolder
                enabled: !PhoneSync.busy
                onEditingFinished: Settings.phoneFolder = text.trim()
            }
        }
        SettingRow {
            title: qsTr("Úložiště v telefonu")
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
            title: qsTr("Telefon")
            visible: PhoneSync.phones.length > 1 || (PhoneSync.phones.length > 0 && !PhoneSync.phoneId)

            Picker {
                enabled: !PhoneSync.busy
                none: qsTr("Vybrat")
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
