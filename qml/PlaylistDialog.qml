import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Puls

// Asks for the link to a playlist that the library is to follow, and where its songs belong.
Popup {
    id: root

    property bool own: true // a folder with the name of the playlist
    property string folder
    property string trouble

    function add() {
        trouble = Playlists.add(field.text, folder, own);
        if (!trouble)
            close();
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent.width - 40)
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
    onAboutToShow: {
        own = Settings.splitPlaylists;
        folder = own ? "" : Settings.downloadFolder;
        field.text = Playlists.linkIn(App.clipboardText());
        trouble = "";
    }
    onOpened: field.forceActiveFocus()

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Sync a playlist")
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        TextBox {
            id: field

            Layout.fillWidth: true
            icon: "link"
            clearable: true
            placeholderText: qsTr("Link to a playlist")
            onTextChanged: root.trouble = ""
            onAccepted: root.add()
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: qsTr("Save to")
                color: Theme.dim
                font.pixelSize: 13
            }
            PillButton {
                id: folderButton

                Layout.maximumWidth: root.width * 0.6
                icon: "folder"
                text: root.own ? qsTr("A folder with its name") : root.folder || qsTr("Main folder")
                onClicked: folderMenu.popup(folderButton, 0, folderButton.height + 4)
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.trouble || qsTr("The playlist has to be public or unlisted. Songs that you already have are not downloaded again.")
            color: root.trouble ? Theme.danger : Theme.dim
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.topMargin: 8
            Layout.alignment: Qt.AlignRight
            spacing: 8

            PillButton {
                text: qsTr("Cancel")
                onClicked: root.close()
            }
            PillButton {
                text: qsTr("Add")
                strong: true
                enabled: field.text
                onClicked: root.add()
            }
        }
    }

    FolderMenu {
        id: folderMenu

        height: Math.min(implicitHeight, 360)
        current: root.folder
        own: root.own
        offersOwn: true
        onOwnChosen: root.own = true
        onChosen: folder => {
            root.own = false;
            root.folder = folder;
        }
    }
}
