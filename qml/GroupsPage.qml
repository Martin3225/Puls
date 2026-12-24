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
        else {
            header.show();
            search.forceActiveFocus();
        }
    }

    Item {
        anchors.fill: parent
        visible: !root.opened

        GridView {
            id: view

            readonly property int columns: Math.max(2, Math.round((width - 16) / 216))

            anchors.fill: parent
            leftMargin: 8
            topMargin: header.inset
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
            ScrollBar.vertical: SlimScroll {
                inset: header.shown
            }

            SmoothWheel {
                flick: view
                step: view.cellHeight * 0.75
            }
        }
        HidingHeader {
            id: header

            flick: view
            pinned: search.text !== ""

            PageHeader {
                width: parent.width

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
