import QtQuick
import QtQuick.Controls.Basic
import Puls

// Folders or artists, and the songs of the one that was opened.
Item {
    id: root

    required property SongMenu menu
    required property int kind
    property string openedName
    property var marked: null // the key of what is chosen by the keyboard; an empty one is a key too
    readonly property bool opened: detail.active
    readonly property SongsPage inside: detail.item as SongsPage

    function open(key: string, name: string) {
        openedName = name;
        detail.key = key;
        detail.active = true;
    }
    function close() {
        detail.active = false;
    }
    function focusSearch() {
        header.show();
        find.show();
    }
    // The keyboard, see LibraryPane.
    function press(key: int, typing: bool): bool {
        view.forceLayout(); // the search may have just changed
        const row = markedRow();
        const sight = Math.ceil((view.contentY - view.originY + header.shown) / view.cellHeight - 0.1);
        const next = steps.follow(key, row, Math.max(0, Math.min(groups.count - 1, sight * view.columns)), typing);
        if (next === null)
            return false;
        if (next !== row) {
            marked = next < 0 ? null : groups.keyAt(next);
            uncover(next);
        }
        return true;
    }
    function uncover(row: int) {
        const top = Math.floor(Math.max(0, row) / view.columns) * view.cellHeight + view.originY;
        wheel.uncover(top - header.inset, top + view.cellHeight + 12);
    }
    function markedRow(): int {
        return marked === null ? -1 : groups.rowOf(marked);
    }
    function openRow(row: int) {
        if (row >= 0 && row < groups.count)
            open(groups.keyAt(row), groups.nameAt(row));
    }
    function accept() {
        openRow(markedRow());
    }
    function unmark() {
        marked = null;
    }
    function goBack() {
        if (find.open)
            find.close();
        else
            unmark();
    }

    onVisibleChanged: {
        if (!visible)
            unmark();
    }

    Steps {
        id: steps

        parts: [groups.count]
        columns: view.columns
        page: Math.max(1, Math.floor((view.height - header.inset) / view.cellHeight))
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
                id: groups

                kind: root.kind
                search: find.text
            }
            delegate: GroupTile {
                marked: key === root.marked
                onOpened: (key, name) => root.open(key, name)
            }
            ScrollBar.vertical: SlimScroll {
                inset: header.shown
            }

            SmoothWheel {
                id: wheel

                flick: view
                step: view.cellHeight * 0.75
            }
        }
        HidingHeader {
            id: header

            flick: view
            pinned: find.text !== "" || root.marked !== null
            led: root.marked !== null
            onInsetChanged: {
                if (led)
                    root.uncover(root.markedRow());
            }

            FindBar {
                id: find

                width: parent.width
                placeholderText: root.kind === GroupList.Folders ? qsTr("Search folders") : qsTr("Search artists")
                list: root
                onTextChanged: root.unmark()
                onOpenChanged: root.unmark()
                onAccepted: root.openRow(Math.max(0, root.markedRow()))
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
