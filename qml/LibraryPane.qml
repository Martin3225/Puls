import QtQuick
import Puls

// The left side of the window: tabs and the page chosen by them.
Item {
    id: root

    required property Window window
    required property SongMenu menu
    property string page: "songs"
    property bool showWindowButtons: false
    readonly property var pages: [
        {
            page: "songs",
            icon: "note",
            label: qsTr("Songs")
        },
        {
            page: "folders",
            icon: "folder",
            label: qsTr("Folders")
        },
        {
            page: "artists",
            icon: "artist",
            label: qsTr("Artists")
        },
        {
            page: "mixes",
            icon: "mix",
            label: qsTr("Mixes")
        },
        {
            page: "statistics",
            icon: "stats",
            label: qsTr("Statistics")
        },
        {
            page: "queue",
            icon: "queue",
            label: qsTr("Queue")
        },
        {
            page: "downloads",
            icon: "download",
            label: qsTr("Downloads")
        },
        {
            page: "phone",
            icon: "phone",
            label: qsTr("Phone")
        },
        {
            page: "settings",
            icon: "settings",
            label: qsTr("Settings")
        }
    ]

    signal recapRequested(int period, string day)
    signal soundRequested

    function show(name: string) {
        page = name;
    }
    function current(): Item {
        for (let i = 0; i < stack.count; ++i) {
            const loader = stack.itemAt(i) as Loader;
            if (loader.visible)
                return loader.item;
        }
        return null;
    }
    function search() {
        const item = current();
        const songs = item?.inside ?? item; // of the folder, artist or mix that is open
        if (songs?.focusSearch) {
            songs.focusSearch();
        } else {
            page = "songs";
            Qt.callLater(() => (root.current() as SongsPage)?.focusSearch());
        }
    }

    // The keyboard. A page with a list knows what is marked in it: press() moves the mark and tells
    // whether the key was for it, accept() plays or opens it, chosen() is the song, unmark() and goBack()
    // take it away. The mark is there only after somebody has pressed one of those keys.
    readonly property bool listed: ["songs", "folders", "artists", "mixes", "queue"].includes(page)

    function target(): Item {
        const item = current();
        return item?.inside ?? item;
    }
    function press(key: int): bool {
        return target()?.press?.(key, false) ?? false;
    }
    function accept() {
        target()?.accept?.();
    }
    function chosen(): double {
        return target()?.chosen?.() ?? 0;
    }
    function openMenu() {
        target()?.openMenu?.();
    }
    function goBack() {
        target()?.goBack?.();
    }
    function unmark() {
        target()?.unmark?.();
        current()?.unmark?.();
    }
    function showCurrent() {
        if (target()?.showCurrent?.())
            return;
        page = "songs";
        Qt.callLater(() => (root.current() as SongsPage)?.showCurrent());
    }
    function choose(name: string) {
        if (page === name && current()?.close)
            current().close();
        page = name;
    }
    function step(by: int) {
        const at = pages.findIndex(item => item.page === page);
        page = pages[(at + by + pages.length) % pages.length].page;
    }

    function openFolder(folder: string) {
        page = "folders";
        Qt.callLater(() => (root.current() as GroupsPage)?.open(folder, folder.split("/").pop()));
    }
    function openArtist(artist: string) {
        page = "artists";
        Qt.callLater(() => (root.current() as GroupsPage)?.open(artist, artist));
    }

    MoveArea {
        width: parent.width
        height: 56
    }
    TabStrip {
        x: 12
        y: 10
        tabs: root.pages
        current: root.page
        room: viewButton.x - x - 6
        busy: Downloads.pending > 0 ? "downloads" : PhoneSync.busy ? "phone" : ""
        onChosen: page => root.choose(page)
    }
    ViewButton {
        id: viewButton

        x: (buttons.visible ? buttons.x : root.width) - width - 12
        y: 11
        visible: root.page === "songs"
    }
    WindowButtons {
        id: buttons

        compact: root.width < 560
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        window: root.window
        visible: root.showWindowButtons && !Settings.systemFrame
    }

    // Whoever goes on with the mouse does not need the mark any more.
    Item {
        anchors.fill: parent
        z: 1

        PointHandler {
            acceptedButtons: Qt.AllButtons
            onActiveChanged: {
                if (active)
                    root.unmark();
            }
        }
        WheelHandler {
            target: null
            blocking: false
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: root.unmark()
        }
    }

    Component {
        id: songsPage
        SongsPage {
            menu: root.menu
        }
    }
    Component {
        id: foldersPage
        GroupsPage {
            menu: root.menu
            kind: GroupList.Folders
        }
    }
    Component {
        id: artistsPage
        GroupsPage {
            menu: root.menu
            kind: GroupList.Artists
        }
    }
    Component {
        id: mixesPage
        MixesPage {
            menu: root.menu
        }
    }
    Component {
        id: statisticsPage
        StatisticsPage {
            menu: root.menu
            onRecapRequested: (period, day) => root.recapRequested(period, day)
            onArtistRequested: artist => root.openArtist(artist)
        }
    }
    Component {
        id: queuePage
        QueuePage {
            menu: root.menu
        }
    }
    Component {
        id: downloadsPage
        DownloadsPage {}
    }
    Component {
        id: syncPage
        SyncPage {}
    }
    Component {
        id: settingsPage
        SettingsPage {
            onSoundRequested: root.soundRequested()
        }
    }

    // Pages are made when first needed and then kept, so going back to one is instant.
    Repeater {
        id: stack

        model: [["songs", songsPage], ["folders", foldersPage], ["artists", artistsPage], ["mixes", mixesPage], ["statistics", statisticsPage], ["queue", queuePage], ["downloads", downloadsPage], ["phone", syncPage], ["settings", settingsPage]]

        Loader {
            required property var modelData
            readonly property bool wanted: root.page === modelData[0]

            y: 56
            width: root.width
            height: root.height - y
            active: false
            visible: wanted
            sourceComponent: modelData[1]
            onWantedChanged: {
                if (wanted)
                    active = true;
            }
            Component.onCompleted: {
                if (wanted)
                    active = true;
            }
        }
    }
}
