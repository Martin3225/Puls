import QtQuick
import QtQuick.Layouts
import Puls

// All songs, or those of one folder, artist or mix when `heading` is set.
Item {
    id: root

    required property SongMenu menu
    property string heading
    property string emptyText: search.text ? qsTr("Nic neodpovídá hledání") : qsTr("Žádné skladby")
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
        search.forceActiveFocus();
        search.selectAll();
    }
    function reveal(track: double) {
        view.reveal(track);
    }

    SongList {
        id: songs

        search: search.text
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
        pinned: search.text !== "" || viewMenu.visible

        PageHeader {
            width: parent.width
            title: root.heading
            subtitle: root.heading ? App.songs(songs.count) + "  ·  " + App.longTime(songs.totalSeconds) : ""
            canGoBack: root.heading
            onBack: root.back()

            PillButton {
                text: root.mix ? qsTr("Přehrát") : qsTr("Zamíchat")
                icon: root.mix ? "play" : "shuffle"
                strong: true
                visible: root.heading && songs.count > 0
                onClicked: root.mix ? songs.play(0) : songs.playShuffled()
            }
            IconButton {
                icon: "refresh"
                tip: qsTr("Vybrat jiné skladby")
                visible: root.renewable
                onClicked: root.renewRequested()
            }
            TextBox {
                id: search

                Layout.fillWidth: true
                Layout.maximumWidth: root.heading ? 190 : 100000
                visible: !root.heading || root.width > 560
                icon: "search"
                clearable: true
                placeholderText: root.heading ? qsTr("Hledat") : qsTr("Hledat v %1").arg(App.plural(Library.count, qsTr("skladbě"), qsTr("skladbách"),
                                                                                                     qsTr("skladbách")))
                Keys.onEscapePressed: {
                    clear();
                    root.forceActiveFocus();
                }
                onAccepted: {
                    if (songs.count > 0)
                        songs.play(0);
                }
            }
            IconButton {
                id: viewButton

                icon: "sort"
                tip: qsTr("Zobrazení a řazení")
                onClicked: viewMenu.popup(viewButton, 0, height + 4)

                DropMenu {
                    id: viewMenu

                    MenuEntry {
                        text: qsTr("Obaly")
                        iconName: "grid"
                        chosen: Settings.grid
                        onTriggered: Settings.grid = true
                    }
                    MenuEntry {
                        text: qsTr("Seznam")
                        iconName: "list"
                        chosen: !Settings.grid
                        onTriggered: Settings.grid = false
                    }
                    DropMenu.Line {
                        visible: root.sortable
                    }
                    Repeater {
                        model: !root.sortable ? [] : [qsTr("Datum souboru"), qsTr("Název"), qsTr("Interpret"), qsTr("Délka"), qsTr("Počet přehrání"),
                            qsTr("Naposledy přehrané"), qsTr("Hodnocení")]

                        MenuEntry {
                            required property int index
                            required property string modelData

                            text: modelData
                            chosen: Settings.sort === index
                            onTriggered: {
                                Settings.ascending = index === SongList.ByTitle || index === SongList.ByArtist;
                                Settings.sort = index;
                            }
                        }
                    }
                    DropMenu.Line {
                        visible: root.sortable
                    }
                    MenuEntry {
                        visible: root.sortable
                        text: qsTr("Obrátit pořadí")
                        iconName: Settings.ascending ? "up" : "down"
                        onTriggered: Settings.ascending = !Settings.ascending
                    }
                }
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
