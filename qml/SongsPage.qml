import QtQuick
import QtQuick.Layouts
import Puls

// All songs, or those of one folder, artist or mix when `heading` is set.
Item {
    id: root

    required property SongMenu menu
    property string heading
    property string emptyText: find.text ? qsTr("Nothing matches the search") : qsTr("No songs")
    property alias scope: songs.scope
    property alias key: songs.key
    property bool sortable: true
    property bool mix: false // the order is part of it
    property bool renewable: false
    readonly property SongList songs: songs

    signal back
    signal renewRequested

    function focusSearch() {
        header.show();
        find.show();
    }
    function reveal(track: double) {
        view.reveal(track);
    }

    SongList {
        id: songs

        search: find.text
        sort: Settings.sort
        ascending: Settings.ascending
    }

    SongsView {
        id: view

        anchors.fill: parent
        songs: songs
        menu: root.menu
        topMargin: header.inset
        covered: header.shown
        showPlays: Settings.sort === SongList.ByPlays
        emptyText: root.emptyText
    }
    HidingHeader {
        id: header

        flick: view.flick
        pinned: find.text !== "" || view.marked > 0 || viewButton.choosing

        PageHeader {
            width: parent.width
            visible: root.heading
            title: root.heading
            subtitle: App.songs(songs.count) + "  ·  " + App.longTime(songs.totalSeconds)
            canGoBack: true
            onBack: root.back()

            PillButton {
                text: root.mix ? qsTr("Play") : qsTr("Shuffle")
                icon: root.mix ? "play" : "shuffle"
                strong: true
                visible: songs.count > 0
                onClicked: root.mix ? songs.play(0) : songs.playShuffled()
            }
            IconButton {
                icon: "refresh"
                tip: qsTr("Pick other songs")
                visible: root.renewable
                onClicked: root.renewRequested()
            }
            ViewButton {
                id: viewButton

                sortable: root.sortable
            }
        }
        FindBar {
            id: find

            width: parent.width
            placeholderText: root.heading ? qsTr("Search") : qsTr("Search %Ln song(s)", "", Library.count)
            list: view
            onTextChanged: view.marked = 0
            onOpenChanged: view.marked = 0
            onAccepted: {
                if (songs.count > 0)
                    songs.play(Math.max(0, songs.rowOf(view.marked)));
            }
        }
        Rectangle {
            x: 18
            width: parent.width - 36
            height: trouble.height + 28
            radius: 16
            color: Theme.card
            visible: Library.trouble && !Library.scanning

            Label {
                id: trouble

                x: 18
                y: 14
                width: parent.width - 36
                wrapMode: Text.Wrap
                text: Library.trouble
            }
        }
    }
}
