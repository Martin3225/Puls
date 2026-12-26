import QtQuick
import QtQuick.Controls.Basic
import Puls

// Songs as a grid of covers or as rows.
Item {
    id: root

    required property SongList songs
    required property SongMenu menu
    property bool grid: Settings.grid
    property bool showPlays: false
    property string emptyText: qsTr("There is nothing here")
    property real topMargin: 4
    property real covered: 0 // so much of the top is under the header just now
    property double marked: 0 // the song chosen by the keyboard, 0 when there is none
    readonly property Flickable flick: grid ? tiles.item as Flickable : rows.item as Flickable
    readonly property SmoothWheel wheel: grid ? (tiles.item as GridView)?.wheel ?? null : (rows.item as ListView)?.wheel ?? null

    function activate(row: int, track: double) {
        if (track === Player.trackId)
            Player.toggle();
        else
            songs.play(row);
    }
    function reveal(track: double) {
        const row = songs.rowOf(track);
        if (row >= 0) {
            if (grid)
                (tiles.item as GridView)?.positionViewAtIndex(row, GridView.Center);
            else
                (rows.item as ListView)?.positionViewAtIndex(row, ListView.Center);
        }
    }

    // Glides to the song that plays.
    function findCurrent() {
        const top = jump.place + (flick?.originY ?? 0) - (flick.height - jump.rowHeight) / 2;
        wheel?.travelTo(top);
    }

    // Marks another song when the key leads to one.
    function press(key: int, typing: bool): bool {
        (grid ? tiles.item as GridView : rows.item as ListView).forceLayout(); // the search may have just changed
        const row = songs.rowOf(marked);
        const sight = Math.ceil((flick.contentY - flick.originY + covered) / jump.rowHeight - 0.1);
        const next = steps.follow(key, row, Math.max(0, Math.min(songs.count - 1, sight * steps.columns)), typing);
        if (next === null)
            return false;
        if (next !== row)
            mark(next);
        return true;
    }
    function mark(row: int) {
        marked = row < 0 ? 0 : songs.trackAt(row);
        uncover(row);
    }
    function uncover(row: int) {
        const top = Math.floor(Math.max(0, row) / steps.columns) * jump.rowHeight + flick.originY;
        wheel.uncover(top - topMargin, top + jump.rowHeight + 12);
    }
    function markCurrent() {
        marked = Player.trackId;
        jump.look();
        findCurrent();
    }
    function openMenu() {
        const row = songs.rowOf(marked);
        const item = (grid ? (tiles.item as GridView)?.itemAtIndex(row) : (rows.item as ListView)?.itemAtIndex(row)) ?? root;
        if (row >= 0)
            menu.openAt(marked, item, 110, 40);
    }

    onTopMarginChanged: {
        if (marked > 0)
            uncover(songs.rowOf(marked)); // the box for searching is just sliding out
    }
    onVisibleChanged: {
        if (!visible)
            marked = 0;
    }

    Steps {
        id: steps

        parts: [root.songs.count]
        columns: jump.columns
        page: Math.max(1, Math.floor((root.height - root.topMargin) / jump.rowHeight))
    }
    HoverHandler {
        id: hover
    }
    Loader {
        id: tiles

        anchors.fill: parent
        active: root.grid
        sourceComponent: GridView {
            id: gridView

            readonly property int columns: Math.max(2, Math.round((width - 16) / 216))
            readonly property alias wheel: tilesWheel

            anchors.fill: parent
            leftMargin: 8
            topMargin: root.topMargin
            bottomMargin: 12
            cellWidth: Math.floor((width - 16) / columns)
            cellHeight: Math.round((cellWidth - 20) * 9 / 16) + 60
            cacheBuffer: 800
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            acceptedButtons: Qt.NoButton
            clip: true
            model: root.songs
            delegate: SongTile {
                menu: root.menu
                marked: trackId === root.marked
                onActivated: root.activate(index, trackId)
            }
            ScrollBar.vertical: SlimScroll {
                inset: root.covered
            }

            SmoothWheel {
                id: tilesWheel

                flick: gridView
                step: gridView.cellHeight * 0.75
            }
        }
    }
    Loader {
        id: rows

        anchors.fill: parent
        active: !root.grid
        sourceComponent: ListView {
            id: listView

            readonly property alias wheel: rowsWheel

            anchors.fill: parent
            topMargin: root.topMargin
            bottomMargin: 12
            cacheBuffer: 800
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            acceptedButtons: Qt.NoButton
            clip: true
            model: root.songs
            delegate: SongRow {
                menu: root.menu
                marked: trackId === root.marked
                showPlays: root.showPlays
                onActivated: root.activate(index, trackId)
            }
            ScrollBar.vertical: SlimScroll {
                inset: root.covered
            }

            SmoothWheel {
                id: rowsWheel

                flick: listView
                step: 150
            }
        }
    }
    Label {
        anchors.centerIn: parent
        width: Math.min(parent.width - 60, 360)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: root.emptyText
        color: Theme.dim
        visible: root.songs.count === 0
    }
    JumpButton {
        id: jump

        function look() {
            row = root.songs.rowOf(Player.trackId);
        }

        flick: root.flick
        columns: root.grid ? (tiles.item as GridView)?.columns ?? 1 : 1
        rowHeight: root.grid ? (tiles.item as GridView)?.cellHeight ?? 1 : 62
        inset: root.covered
        wanted: hover.hovered
        onClicked: root.findCurrent()
        Component.onCompleted: look()
    }
    Connections {
        target: Player

        function onTrackChanged() {
            jump.look();
        }
    }
    Connections {
        target: root.songs

        function onModelReset() {
            Qt.callLater(jump.look);
        }
        function onRowsInserted() {
            Qt.callLater(jump.look);
        }
        function onRowsRemoved() {
            Qt.callLater(jump.look);
        }
        function onRowsMoved() {
            Qt.callLater(jump.look);
        }
    }
}
