import QtQuick
import QtQuick.Layouts
import Puls

// The playlists that the library follows.
Section {
    id: root

    title: qsTr("Synced playlists")

    Repeater {
        model: Playlists

        RowLayout {
            id: playlist

            required property int index
            required property string name
            required property string folder
            required property string detail
            required property bool busy
            required property bool failed

            Layout.fillWidth: true
            Layout.minimumHeight: 52
            Layout.topMargin: about.lineCount > 1 ? 6 : 0
            Layout.bottomMargin: Layout.topMargin
            spacing: 2

            Icon {
                Layout.rightMargin: 12
                name: "list"
                size: 20
                color: Theme.dim
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: playlist.name
                    font.weight: Font.Medium
                }
                Label {
                    id: about

                    Layout.fillWidth: true
                    text: playlist.detail
                    color: playlist.failed ? Theme.danger : Theme.dim
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }
            IconButton {
                icon: "refresh"
                tip: qsTr("Check now")
                enabled: !playlist.busy
                onClicked: Playlists.check(playlist.index)
            }
            IconButton {
                id: folderButton

                icon: "folder"
                tip: qsTr("Folder for new songs")
                onClicked: {
                    folderMenu.row = playlist.index;
                    folderMenu.current = playlist.folder;
                    folderMenu.popup(folderButton, 0, folderButton.height + 4);
                }
            }
            IconButton {
                icon: "trash"
                tip: qsTr("Stop syncing")
                onClicked: {
                    App.notify(qsTr("%1 is no longer synced, the songs stay").arg(playlist.name));
                    Playlists.remove(playlist.index);
                }
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: Theme.line
        visible: Playlists.count > 0
    }
    SettingRow {
        title: qsTr("Download new songs at every start")
        note: qsTr("Puls looks into the playlists by itself, quietly in the background")
        visible: Playlists.count > 0

        PillButton {
            text: qsTr("Check all now")
            enabled: !Playlists.checking
            visible: Playlists.count > 1
            onClicked: Playlists.checkAll()
        }
        Toggle {
            name: qsTr("Download new songs at every start")
            anchors.verticalCenter: parent.verticalCenter
            checked: Settings.syncAtStart
            onToggled: checked => Settings.syncAtStart = checked
        }
    }
    SettingRow {
        title: qsTr("Add a playlist")
        note: qsTr("What you add to it on YouTube gets into your library. Nothing is ever deleted here, and what you delete yourself does not come back.")

        PillButton {
            text: qsTr("Add")
            icon: "plus"
            onClicked: dialog.open()
        }
    }
    FolderMenu {
        id: folderMenu

        property int row

        height: Math.min(implicitHeight, 420)
        onChosen: folder => Playlists.setFolder(row, folder)
    }
    PlaylistDialog {
        id: dialog
    }
}
