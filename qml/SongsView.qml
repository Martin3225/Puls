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
    property string emptyText: qsTr("Nic tu není")
    readonly property Flickable flick: grid ? tiles.item as Flickable : rows.item as Flickable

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

    Loader {
        id: tiles

        anchors.fill: parent
        active: root.grid
        sourceComponent: GridView {
            id: gridView

            readonly property int columns: Math.max(2, Math.round((width - 16) / 216))

            anchors.fill: parent
            leftMargin: 8
            topMargin: 4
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
                view: root
            }
            ScrollBar.vertical: SlimScroll {}

            SmoothWheel {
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

            anchors.fill: parent
            topMargin: 4
            bottomMargin: 12
            cacheBuffer: 800
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            acceptedButtons: Qt.NoButton
            clip: true
            model: root.songs
            delegate: SongRow {
                menu: root.menu
                showPlays: root.showPlays
                onActivated: root.activate(index, trackId)
            }
            ScrollBar.vertical: SlimScroll {}

            SmoothWheel {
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
}
