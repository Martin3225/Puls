import QtQuick
import QtQuick.Controls.Basic
import Puls

// The one context menu for songs, wherever they are shown.
DropMenu {
    id: root

    property double trackId: 0
    property var song: ({})
    property bool videoOn: false
    readonly property bool playing: trackId === Player.trackId
    readonly property bool guest: song.guest ?? false // what belongs to the library makes no sense for it

    signal editRequested(double track)
    signal similarRequested(double track)
    signal videoRequested(double track)
    signal folderRequested(string folder)
    signal artistRequested(string artist)

    function openFor(track: double, item: Item) {
        trackId = track;
        song = App.details(track);
        if (song.trackId)
            popup(item, 0, item.height + 4);
    }
    function openAt(track: double, item: Item, x: real, y: real) {
        trackId = track;
        song = App.details(track);
        if (song.trackId)
            popup(item, x, y);
    }
    function toggleMood(mood: string) {
        const moods = Array.from(song.moods ?? []);
        const at = moods.indexOf(mood);
        if (at >= 0)
            moods.splice(at, 1);
        else
            moods.push(mood);
        Library.setMoods(trackId, moods);
        song = App.details(trackId);
    }

    MenuEntry {
        text: qsTr("Play next")
        iconName: "play-next"
        onTriggered: App.playNext(root.trackId)
    }
    MenuEntry {
        text: qsTr("Add to the end of the queue")
        iconName: "queue"
        onTriggered: App.enqueue(root.trackId)
    }
    MenuEntry {
        text: qsTr("Play similar songs")
        iconName: "mix"
        onTriggered: root.similarRequested(root.trackId)
    }
    DropMenu.Line {
        visible: !root.guest
    }
    MenuEntry {
        visible: !root.guest
        text: root.song.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
        iconName: root.song.favorite ? "heart-filled" : "heart"
        onTriggered: Library.setFavorite(root.trackId, !root.song.favorite)
    }
    MenuItem {
        id: stars

        function rate(value: int) {
            Library.setRating(root.trackId, value);
            root.song = App.details(root.trackId);
        }

        visible: !root.guest
        implicitWidth: 270
        implicitHeight: visible ? 38 : 0
        padding: 0
        background: Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: 8
            color: Theme.hover
            visible: stars.visualFocus // the mouse points at the stars themselves
        }
        Keys.onLeftPressed: stars.rate(Math.max(0, (root.song.rating ?? 0) - 1))
        Keys.onRightPressed: stars.rate(Math.min(5, (root.song.rating ?? 0) + 1))
        contentItem: Item {
            Stars {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                rating: root.song.rating ?? 0
                onRated: value => stars.rate(value)
            }
        }
    }
    DropMenu {
        title: qsTr("Mood")
        enabled: !root.guest

        Repeater {
            model: App.moods()

            MenuEntry {
                required property var modelData

                text: modelData.text
                iconName: (root.song.moods ?? []).includes(modelData.value) ? "check" : ""
                onTriggered: root.toggleMood(modelData.value)
            }
        }
    }
    DropMenu.Line {}
    MenuEntry {
        readonly property bool shown: root.playing && root.videoOn

        text: shown ? qsTr("Turn off the video") : qsTr("Play the video")
        iconName: "video"
        hint: root.playing ? "V" : ""
        enabled: shown || !!root.song.youtubeId
        onTriggered: root.videoRequested(root.trackId)
    }
    MenuEntry {
        text: qsTr("Copy the link")
        iconName: "link"
        hint: "Ctrl+Shift+C"
        enabled: !!root.song.link
        onTriggered: App.copyLink(root.trackId)
    }
    MenuEntry {
        text: qsTr("Open in the browser")
        iconName: "open"
        enabled: !!root.song.link
        onTriggered: App.openLink(root.trackId)
    }
    DropMenu.Line {}
    MenuEntry {
        text: qsTr("Edit metadata")
        iconName: "edit"
        hint: "Ctrl+E"
        onTriggered: root.editRequested(root.trackId)
    }
    MenuEntry {
        text: qsTr("Show the file in its folder")
        iconName: "folder"
        onTriggered: App.showInFolder(root.trackId)
    }
    MenuEntry {
        text: qsTr("Everything by %1").arg(root.song.shownArtist ?? "")
        iconName: "artist"
        visible: !!root.song.shownArtist && !root.guest
        onTriggered: root.artistRequested(root.song.shownArtist)
    }
    MenuEntry {
        text: qsTr("Whole folder: %1").arg((root.song.folder ?? "").split("/").pop())
        iconName: "grid"
        visible: !!root.song.folder && !root.guest
        onTriggered: root.folderRequested(root.song.folder)
    }
}
