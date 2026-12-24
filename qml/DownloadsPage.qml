import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Puls

// Songs from links.
Item {
    id: root

    function focusSearch() {
        field.forceActiveFocus();
    }
    function start() {
        if (Downloads.add(field.text) > 0)
            field.clear();
        else
            App.notify(qsTr("Tohle není odkaz"));
    }

    onVisibleChanged: {
        if (visible)
            Downloads.checkAvailable();
    }

    HidingHeader {
        id: header

        flick: view
        pinned: true

        PageHeader {
            width: parent.width

            TextBox {
                id: field

                Layout.fillWidth: true
                icon: "link"
                clearable: true
                placeholderText: qsTr("Odkaz na video nebo playlist")
                onAccepted: root.start()
                Keys.onEscapePressed: {
                    clear();
                    root.forceActiveFocus();
                }
            }
            PillButton {
                text: qsTr("Stáhnout")
                strong: true
                enabled: field.text
                onClicked: root.start()
            }
        }
        RowLayout {
            x: 18
            width: parent.width - 32
            height: 44
            spacing: 8

            Label {
                text: qsTr("Ukládat do")
                color: Theme.dim
                font.pixelSize: 13
            }
            PillButton {
                id: folderButton

                Layout.maximumWidth: root.width * 0.5
                icon: "folder"
                text: Settings.downloadFolder || qsTr("Hlavní složka")
                onClicked: folderMenu.popup(folderButton, 0, folderButton.height + 4)
            }
            Item {
                Layout.fillWidth: true
            }
            PillButton {
                text: qsTr("Uklidit hotové")
                visible: Downloads.count > Downloads.pending
                onClicked: Downloads.clearFinished()
            }
        }
        Rectangle {
            x: 18
            width: parent.width - 36
            height: missing.height + 36
            radius: 16
            color: Theme.card
            visible: !Downloads.available

            Column {
                id: missing

                x: 18
                y: 18
                width: parent.width - 36
                spacing: 10

                Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Ke stahování je potřeba program yt-dlp. Nainstaluješ ho v terminálu tímhle příkazem:")
                }
                Row {
                    spacing: 10

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "sudo pacman -S yt-dlp deno"
                        font.family: "monospace"
                        font.weight: Font.Medium
                    }
                    PillButton {
                        text: qsTr("Zkopírovat")
                        onClicked: App.copyText("sudo pacman -S yt-dlp deno")
                    }
                }
            }
        }
    }
    ListView {
        id: view

        anchors.fill: parent
        topMargin: header.inset
        bottomMargin: 12
        cacheBuffer: 600
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        clip: true
        model: Downloads
        delegate: DownloadRow {}
        ScrollBar.vertical: SlimScroll {
            inset: header.shown
        }

        SmoothWheel {
            flick: view
            step: 150
        }
        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 60, 420)
            spacing: 10
            visible: Downloads.count === 0 && Downloads.available

            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "download"
                size: 40
                color: Theme.faint
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Zkopíruj odkaz a zmáčkni Ctrl+V kdekoliv v okně")
                font.weight: Font.Medium
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.dim
                font.pixelSize: 13
                text: qsTr("Uloží se zvuk v m4a s celým náhledem, názvem, interpretem, popisem a odkazem. Co už v knihovně máš, to se přeskočí.")
            }
        }
    }

    DropMenu {
        id: folderMenu

        property var folders: []

        height: Math.min(implicitHeight, root.height - 60)
        onAboutToShow: folders = Downloads.folders()

        Repeater {
            model: folderMenu.folders

            MenuEntry {
                required property string modelData

                text: modelData || qsTr("Hlavní složka")
                iconName: modelData === Settings.downloadFolder ? "check" : "folder"
                onTriggered: Settings.downloadFolder = modelData
            }
        }
    }
}
