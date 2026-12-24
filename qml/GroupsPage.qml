import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Puls

// Folders or artists, and the songs of the one that was opened.
Item {
    id: root

    required property SongMenu menu
    required property int kind
    property string openedName
    readonly property bool opened: detail.active

    function open(key: string, name: string) {
        openedName = name;
        detail.key = key;
        detail.active = true;
    }
    function close() {
        detail.active = false;
    }
    function focusSearch() {
        if (detail.item)
            (detail.item as SongsPage).focusSearch();
        else
            search.forceActiveFocus();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: !root.opened

        PageHeader {
            Layout.fillWidth: true

            TextBox {
                id: search

                Layout.fillWidth: true
                icon: "search"
                clearable: true
                placeholderText: root.kind === GroupList.Folders ? qsTr("Hledat složku") : qsTr("Hledat interpreta")
                Keys.onEscapePressed: {
                    clear();
                    root.forceActiveFocus();
                }
            }
        }
        GridView {
            id: view

            readonly property int columns: Math.max(2, Math.round((width - 16) / 216))

            Layout.fillWidth: true
            Layout.fillHeight: true
            leftMargin: 8
            topMargin: 4
            bottomMargin: 12
            cellWidth: Math.floor((width - 16) / columns)
            cellHeight: Math.round((cellWidth - 20) * 9 / 16) + 60
            cacheBuffer: 600
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            acceptedButtons: Qt.NoButton
            clip: true
            model: GroupList {
                kind: root.kind
                search: search.text
            }
            delegate: GroupTile {
                onOpened: (key, name) => root.open(key, name)
            }
            ScrollBar.vertical: SlimScroll {}

            SmoothWheel {
                flick: view
                step: view.cellHeight * 0.75
            }
        }
    }
    Loader {
        id: detail

        property string key

        anchors.fill: parent
        active: false
        sourceComponent: SongsPage {
            menu: root.menu
            heading: root.openedName
            scope: root.kind === GroupList.Folders ? SongList.Folder : SongList.Artist
            key: detail.key
            onBack: root.close()
        }
    }
}
