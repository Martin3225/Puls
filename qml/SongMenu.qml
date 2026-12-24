import QtQuick
import QtQuick.Controls.Basic
import Puls

// The one context menu for songs, wherever they are shown.
DropMenu {
    id: root

    property double trackId: 0
    property var song: ({})
    readonly property bool guest: song.guest ?? false // what belongs to the library makes no sense for it
    readonly property list<string> moodNames: [qsTr("Klidná"), qsTr("Veselá"), qsTr("Smutná"), qsTr("Energická"), qsTr("Epická"),
        qsTr("Temná"), qsTr("Nostalgická"), qsTr("Na soustředění"), qsTr("Na cvičení")]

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
    function toggleMood(name: string) {
        const moods = Array.from(song.moods ?? []);
        const at = moods.indexOf(name);
        if (at >= 0)
            moods.splice(at, 1);
        else
            moods.push(name);
        Library.setMoods(trackId, moods);
        song = App.details(trackId);
    }

    MenuEntry {
        text: qsTr("Zahrát jako další")
        iconName: "play-next"
        onTriggered: App.playNext(root.trackId)
    }
    MenuEntry {
        text: qsTr("Přidat na konec fronty")
        iconName: "queue"
        onTriggered: App.enqueue(root.trackId)
    }
    MenuEntry {
        text: qsTr("Pustit podobné")
        iconName: "mix"
        onTriggered: root.similarRequested(root.trackId)
    }
    DropMenu.Line {
        visible: !root.guest
    }
    MenuEntry {
        visible: !root.guest
        text: root.song.favorite ? qsTr("Odebrat z oblíbených") : qsTr("Přidat k oblíbeným")
        iconName: root.song.favorite ? "heart-filled" : "heart"
        onTriggered: Library.setFavorite(root.trackId, !root.song.favorite)
    }
    MenuItem {
        visible: !root.guest
        implicitWidth: 270
        implicitHeight: visible ? 38 : 0
        padding: 0
        background: null
        contentItem: Item {
            Stars {
                anchors.verticalCenter: parent.verticalCenter
                x: 36
                rating: root.song.rating ?? 0
                onRated: value => {
                    Library.setRating(root.trackId, value);
                    root.song = App.details(root.trackId);
                }
            }
        }
    }
    DropMenu {
        title: qsTr("Nálada")
        enabled: !root.guest

        Repeater {
            model: root.moodNames

            MenuEntry {
                required property string modelData

                text: modelData
                iconName: (root.song.moods ?? []).includes(modelData) ? "check" : ""
                onTriggered: root.toggleMood(modelData)
            }
        }
    }
    DropMenu.Line {}
    MenuEntry {
        text: qsTr("Přehrát video")
        iconName: "video"
        enabled: !!root.song.youtubeId
        onTriggered: root.videoRequested(root.trackId)
    }
    MenuEntry {
        text: qsTr("Zkopírovat odkaz")
        iconName: "link"
        hint: "Ctrl+Shift+C"
        enabled: !!root.song.link
        onTriggered: App.copyLink(root.trackId)
    }
    MenuEntry {
        text: qsTr("Otevřít v prohlížeči")
        iconName: "open"
        enabled: !!root.song.link
        onTriggered: App.openLink(root.trackId)
    }
    DropMenu.Line {}
    MenuEntry {
        text: qsTr("Upravit metadata")
        iconName: "edit"
        hint: "Ctrl+E"
        onTriggered: root.editRequested(root.trackId)
    }
    MenuEntry {
        text: qsTr("Ukázat soubor ve složce")
        iconName: "folder"
        onTriggered: App.showInFolder(root.trackId)
    }
    MenuEntry {
        text: qsTr("Všechno od: %1").arg(root.song.shownArtist ?? "")
        iconName: "artist"
        visible: !!root.song.shownArtist && !root.guest
        onTriggered: root.artistRequested(root.song.shownArtist)
    }
    MenuEntry {
        text: qsTr("Celá složka: %1").arg((root.song.folder ?? "").split("/").pop())
        iconName: "grid"
        visible: !!root.song.folder && !root.guest
        onTriggered: root.folderRequested(root.song.folder)
    }
}
