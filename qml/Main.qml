import QtQuick
import Puls

Window {
    id: window

    readonly property bool folded: width < 780
    readonly property bool floating: visibility === Window.Windowed && !Settings.systemFrame
    property bool playerOpen: false
    property bool video: false // wanted in place of the cover
    readonly property bool calm: !stage.open && !recap.open // nothing lies over the library and the player
    readonly property bool browsing: calm && library.visible && library.listed
    readonly property bool unfolded: folded && playerOpen // the player over the library

    title: player.empty ? "Puls" : player.song.title + " – " + (player.song.artist || "Puls")
    width: Settings.windowWidth
    height: Settings.windowHeight
    minimumWidth: 380
    minimumHeight: 520
    color: "transparent"
    flags: Settings.systemFrame ? Qt.Window : Qt.Window | Qt.FramelessWindowHint

    function download(text: string) {
        if (Downloads.add(text) > 0) {
            stage.close();
            playerOpen = false;
            library.show("downloads");
        } else {
            App.notify(qsTr("There is no link to download here"));
        }
    }

    // What a shortcut is for: the song marked by the keyboard, or the one that plays.
    function subject(): double {
        return browsing && library.chosen() || Player.trackId;
    }
    function turnTo(tab: var) {
        playerOpen = false;
        tab();
    }

    function toggleVideo() {
        const on = stage.open ? !stage.video : !video;
        if (on && !player.song.youtubeId) {
            App.notify(qsTr("This song has no link to a video"));
            return;
        }
        video = on;
        if (stage.open)
            stage.video = on;
        else if (on && folded)
            playerOpen = true;
    }

    onFloatingChanged: App.setShadow(floating, 12)
    onVisibleChanged: {
        if (visible)
            App.setShadow(floating, 12);
    }
    onClosing: close => {
        remember();
        if (Settings.keepRunning && Player.playing) {
            close.accepted = false;
            hide();
        } else {
            App.quit();
        }
    }

    function remember() {
        if (visibility === Window.Windowed) {
            Settings.windowWidth = width;
            Settings.windowHeight = height;
        }
        if (visibility === Window.Windowed || visibility === Window.Maximized)
            Settings.windowMaximized = visibility === Window.Maximized;
    }
    Connections {
        target: Application

        function onAboutToQuit() {
            window.remember();
        }
    }

    Binding {
        target: Visualizer
        property: "wanted"
        value: Settings.pulse && !stage.open
    }
    Binding {
        target: Theme
        property: "corner"
        value: window.floating ? 12 : 0
    }
    Binding {
        target: Theme
        property: "backdrop"
        value: backdrop
    }
    Backdrop {
        id: backdrop

        anchors.fill: parent
        radius: Theme.corner
        pulse: Settings.pulse && !Settings.stillBackdrop ? Visualizer.bass : 0
        visible: !stage.covers
    }

    LibraryPane {
        id: library

        width: window.folded ? parent.width : parent.width - player.width
        height: parent.height - (window.folded ? mini.height : 0)
        window: window
        menu: songMenu
        showWindowButtons: window.folded
        onRecapRequested: (period, day) => recap.show(period, day)
        onSoundRequested: soundDialog.open()
        visible: !stage.covers && (!window.folded || !window.playerOpen || player.y > 0)
    }
    Rectangle {
        x: library.width
        width: 1
        height: parent.height
        color: Theme.line
        visible: !window.folded && !stage.covers
    }
    MiniPlayer {
        id: mini

        width: parent.width
        anchors.bottom: parent.bottom
        visible: window.folded && library.visible
        onOpened: window.playerOpen = true
    }
    Item {
        id: player

        property alias empty: nowPlaying.empty
        property alias song: nowPlaying.song

        x: window.folded ? 0 : window.width - width
        y: window.folded && !window.playerOpen ? window.height : 0
        width: window.folded ? window.width : Math.round(Math.max(350, Math.min(620, window.width * 0.42)))
        height: window.height
        visible: y < window.height && !stage.covers

        Behavior on y {
            enabled: window.folded
            NumberAnimation {
                duration: 260
                easing.type: Easing.OutCubic
            }
        }

        Backdrop {
            anchors.fill: parent
            visible: window.folded
            radius: Theme.corner
        }
        NowPlaying {
            id: nowPlaying

            anchors.fill: parent
            window: window
            menu: songMenu
            film: film
            video: window.video
            folded: window.folded
            onFoldRequested: window.playerOpen = false
            onQueueRequested: {
                window.playerOpen = false;
                library.show("queue");
            }
            onStageRequested: video => stage.show(video)
            onSoundRequested: soundDialog.open()
        }
    }
    Stage {
        id: stage

        // Nothing underneath has to be drawn once it is fully there.
        readonly property bool covers: open && opacity === 1

        anchors.fill: parent
        window: window
        film: film
        onVideoToggled: window.toggleVideo()
    }
    Film {
        id: film

        parent: stage.open ? stage.screen : nowPlaying.screen
        active: stage.open ? stage.video : window.video
        videoId: player.song.youtubeId ?? ""
        radius: !stage.open ? 18 : stage.videoFills ? Theme.corner : 22
        raised: !stage.open
    }

    Recap {
        id: recap

        anchors.fill: parent
        window: window
    }

    ResizeFrame {
        anchors.fill: parent
        window: window
        visible: window.floating
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.corner
        color: "transparent"
        border.color: Theme.dark ? "#1affffff" : "#14000000"
        visible: window.floating
    }

    SongMenu {
        id: songMenu

        videoOn: window.video && (!window.folded || window.playerOpen)
        onEditRequested: track => editor.edit(track)
        onSimilarRequested: track => MixList.playSimilar(track)
        onVideoRequested: track => {
            if (track !== Player.trackId) {
                Player.playTracks([track], 0);
            } else if (songMenu.videoOn) {
                window.video = false;
                return;
            }
            window.video = true;
            window.playerOpen = window.folded;
        }
        onFolderRequested: folder => {
            window.playerOpen = false;
            library.openFolder(folder);
        }
        onArtistRequested: artist => {
            window.playerOpen = false;
            library.openArtist(artist);
        }
    }
    TagEditor {
        id: editor
    }
    SoundDialog {
        id: soundDialog
    }
    ShortcutsDialog {
        id: shortcuts
    }
    Toasts {
        anchors.fill: parent
        lift: mini.visible ? mini.height : 0
    }

    Shortcut {
        sequence: "Space"
        onActivated: Player.toggle()
    }
    Shortcut {
        sequence: "Ctrl+Right"
        onActivated: Player.next()
    }
    Shortcut {
        sequence: "Ctrl+Left"
        onActivated: Player.previous()
    }
    Shortcut {
        sequence: "Right"
        enabled: !recap.open
        onActivated: {
            if (!window.browsing || !library.press(Qt.Key_Right))
                Player.seek(Player.position() + 5);
        }
    }
    Shortcut {
        sequence: "Left"
        enabled: !recap.open
        onActivated: {
            if (!window.browsing || !library.press(Qt.Key_Left))
                Player.seek(Player.position() - 5);
        }
    }
    Shortcut {
        sequence: "Ctrl+Up"
        onActivated: Settings.volume = Math.min(1, Settings.volume + 0.05)
    }
    Shortcut {
        sequence: "Ctrl+Down"
        onActivated: Settings.volume = Math.max(0, Settings.volume - 0.05)
    }
    Shortcut {
        sequences: ["Ctrl+F", "/"]
        onActivated: library.search()
    }
    Shortcut {
        sequence: "Ctrl+Shift+C"
        onActivated: App.copyLink(window.subject())
    }
    Shortcut {
        sequences: [StandardKey.Paste]
        onActivated: window.download(App.clipboardText())
    }
    Connections {
        target: App

        function onLinksOpened(text) {
            window.download(text);
        }
    }
    DropArea {
        id: dropArea

        // Only ever a copy: after a move the other program might delete the file.
        function take(drag: DragEvent) {
            if (drag.hasUrls || drag.hasText)
                drag.accept(Qt.CopyAction);
            else
                drag.accepted = false;
        }

        anchors.fill: parent
        onEntered: drag => take(drag)
        onPositionChanged: drag => take(drag)
        onDropped: drop => {
            take(drop);
            if (drop.hasUrls)
                App.open(drop.urls);
            else
                window.download(drop.text);
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.corner
            color: Qt.alpha(Theme.accent, 0.08)
            border.color: Theme.accent
            border.width: 2
            opacity: dropArea.containsDrag ? 1 : 0
            visible: opacity > 0

            Behavior on opacity {
                NumberAnimation {
                    duration: Theme.normal
                }
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+E"
        onActivated: {
            if (window.subject())
                editor.edit(window.subject());
        }
    }
    Shortcut {
        sequence: "F"
        onActivated: stage.open ? stage.close() : stage.show(false)
    }
    Shortcut {
        sequence: "E"
        onActivated: soundDialog.visible ? soundDialog.close() : soundDialog.open()
    }
    Shortcut {
        sequence: "V"
        onActivated: window.toggleVideo()
    }
    Shortcut {
        sequence: "F11"
        onActivated: {
            if (!stage.open)
                stage.show(window.video && !!player.song.youtubeId);
            stage.toggleFullScreen();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: stage.open && !recap.open
        onActivated: stage.close()
    }
    Shortcut {
        sequence: "Escape"
        enabled: window.browsing || window.calm && window.unfolded
        onActivated: window.unfolded ? window.playerOpen = false : library.goBack()
    }
    Shortcut {
        sequence: "Ctrl+Tab"
        enabled: window.calm
        onActivated: window.turnTo(() => library.step(1))
    }
    Shortcut {
        sequence: "Ctrl+Shift+Tab"
        enabled: window.calm
        onActivated: window.turnTo(() => library.step(-1))
    }
    Instantiator {
        model: library.pages

        Shortcut {
            required property int index
            required property var modelData

            // On a Czech keyboard there are letters in place of the numbers. Some of these keys mean
            // both to Qt, which is not sure then.
            sequences: ["Ctrl+" + (index + 1), "Ctrl+" + "+ěščřžýáí"[index]]
            enabled: window.calm
            onActivated: window.turnTo(() => library.choose(modelData.page))
            onActivatedAmbiguously: window.turnTo(() => library.choose(modelData.page))
        }
    }
    Instantiator {
        model: [["Down", Qt.Key_Down], ["Up", Qt.Key_Up], ["Tab", Qt.Key_Tab], ["Shift+Tab", Qt.Key_Backtab], ["PgDown", Qt.Key_PageDown],
            ["PgUp", Qt.Key_PageUp], ["Home", Qt.Key_Home], ["End", Qt.Key_End]]

        Shortcut {
            required property var modelData

            sequence: modelData[0]
            enabled: window.browsing
            onActivated: library.press(modelData[1])
        }
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: window.browsing
        onActivated: library.accept()
    }
    Shortcut {
        sequences: ["Ctrl+Return", "Ctrl+Enter"]
        enabled: window.browsing && library.page !== "queue"
        onActivated: {
            if (library.chosen())
                App.playNext(library.chosen());
        }
    }
    Shortcut {
        sequences: ["Menu", "Shift+F10"]
        enabled: window.browsing
        onActivated: library.openMenu()
    }
    Shortcut {
        sequence: "Ctrl+D"
        onActivated: {
            const song = App.details(window.subject());
            if (song.trackId && !song.guest)
                Library.setFavorite(song.trackId, !song.favorite);
        }
    }
    Shortcut {
        sequence: "Ctrl+L"
        enabled: window.calm && Player.trackId
        onActivated: window.turnTo(() => library.showCurrent())
    }
    Shortcut {
        sequence: "Delete"
        enabled: window.browsing && library.page === "queue"
        onActivated: (library.current() as QueuePage)?.removeMarked()
    }
    Shortcut {
        sequence: "Alt+Down"
        enabled: window.browsing && library.page === "queue"
        onActivated: (library.current() as QueuePage)?.moveMarked(1)
    }
    Shortcut {
        sequence: "Alt+Up"
        enabled: window.browsing && library.page === "queue"
        onActivated: (library.current() as QueuePage)?.moveMarked(-1)
    }
    Shortcut {
        sequence: "S"
        onActivated: {
            Queue.shuffled = !Queue.shuffled;
            App.notify(Queue.shuffled ? qsTr("Shuffle is on") : qsTr("Shuffle is off"));
        }
    }
    Shortcut {
        sequence: "R"
        onActivated: {
            Queue.cycleRepeat();
            App.notify(Queue.repeat === Queue.Off ? qsTr("Nothing repeats") : Queue.repeat === Queue.All ? qsTr("The queue repeats") : qsTr("This song repeats"));
        }
    }
    Shortcut {
        sequences: ["F1", "?"]
        onActivated: shortcuts.open()
    }
    Shortcut {
        sequence: "Ctrl+Q"
        onActivated: App.quit()
    }
    Shortcut {
        sequence: "Ctrl+,"
        onActivated: library.show("settings")
    }
}
