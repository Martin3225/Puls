import QtQuick
import QtQuick.Layouts
import Puls

// The right side of the window: cover, title, progress and controls.
Item {
    id: root

    required property Window window
    required property SongMenu menu
    required property Film film
    property bool folded: false
    property bool video: false // wanted instead of the cover
    readonly property alias screen: screen // where it goes
    property var song: App.details(Player.trackId)
    property real position: 0
    readonly property bool empty: Player.trackId === 0

    signal foldRequested
    signal queueRequested
    signal editRequested(double track)
    signal stageRequested(bool video)
    signal videoToggled
    signal soundRequested

    function refresh() {
        song = App.details(Player.trackId);
        position = Player.position();
    }

    Connections {
        target: Player
        function onTrackChanged() {
            root.refresh();
        }
        function onSeeked() {
            root.position = Player.position();
        }
        function onPlayingChanged() {
            root.position = Player.position();
        }
    }
    Timer {
        interval: 250
        repeat: true
        running: Player.playing && App.visible && root.visible
        triggeredOnStart: true
        onTriggered: root.position = Player.position()
    }

    MoveArea {
        anchors.fill: parent
    }
    WindowButtons {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 12
        window: root.window
    }
    IconButton {
        x: 12
        y: 10
        icon: "down"
        tip: qsTr("Back to the library")
        visible: root.folded
        onClicked: root.foldRequested()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 60
        anchors.bottomMargin: 20
        anchors.leftMargin: 34
        anchors.rightMargin: 34
        spacing: 0

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 90

            CoverView {
                id: cover

                anchors.centerIn: parent
                width: parent.width
                height: Math.min(parent.height - 8, parent.width)
                pulse: Settings.pulse && !covered ? Visualizer.bass : 0
                opacity: covered ? 0 : 1
                visible: opacity > 0

                readonly property bool covered: root.film.ready && root.film.parent === screen

                Behavior on opacity {
                    NumberAnimation {
                        duration: 350
                    }
                }
            }
            Item {
                id: screen

                anchors.fill: cover
            }
            MouseArea {
                id: picture

                anchors.centerIn: parent
                width: cover.covered ? root.film.width : cover.shownWidth
                height: cover.covered ? root.film.height : cover.shownHeight
                cursorShape: Qt.PointingHandCursor
                enabled: !root.empty
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: event => {
                    if (event.button === Qt.RightButton)
                        root.menu.openAt(Player.trackId, picture, event.x, event.y);
                    else
                        root.stageRequested(root.video && !!root.song.youtubeId);
                }
            }
            Rectangle {
                id: notice

                property bool over: false // nobody needs to read for minutes that there is no video

                anchors.horizontalCenter: parent.horizontalCenter
                y: (parent.height + cover.shownHeight) / 2 - height - 14
                width: Math.min(noticeText.implicitWidth + 32, cover.shownWidth - 20)
                height: noticeText.height + 16
                radius: Math.min(16, height / 2)
                color: "#cc000000"
                opacity: root.video && root.song.youtubeId && !root.film.ready && !over ? 1 : 0
                visible: opacity > 0

                Behavior on opacity {
                    NumberAnimation {
                        duration: Theme.normal
                    }
                }
                Timer {
                    interval: 6000
                    running: root.video && root.film.error
                    onTriggered: notice.over = true
                }
                Connections {
                    target: root.film
                    function onErrorChanged() {
                        notice.over = false;
                    }
                }
                Label {
                    id: noticeText

                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, cover.shownWidth - 52)
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: "white"
                    font.pixelSize: 13
                    text: root.film.error || qsTr("Loading the video…")
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 22
            horizontalAlignment: Text.AlignHCenter
            text: root.empty ? qsTr("Nothing is playing") : root.song.title ?? ""
            font.pixelSize: 21
            font.weight: Font.DemiBold
            maximumLineCount: 2
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 5
            horizontalAlignment: Text.AlignHCenter
            text: root.empty ? qsTr("Choose a song on the left") : root.song.artist || root.song.album || root.song.folder || qsTr("Unknown artist")
            color: Theme.dim
            font.pixelSize: 15
        }

        Row {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 12
            spacing: 4
            enabled: !root.empty

            IconButton {
                icon: root.song.favorite ? "heart-filled" : "heart"
                color: root.song.favorite ? Theme.accent : Theme.text
                tip: root.song.favorite ? qsTr("Remove from favourites") : qsTr("Favourite")
                visible: !root.song.guest
                onClicked: Library.setFavorite(Player.trackId, !root.song.favorite)
            }
            IconButton {
                icon: "video"
                enabled: root.video || !!root.song.youtubeId
                checked: root.video
                color: root.video ? Theme.accent : Theme.text
                tip: root.video ? qsTr("Turn off the video (V)") : qsTr("Play the video (V)")
                onClicked: root.videoToggled()
            }
            IconButton {
                icon: "wave"
                tip: qsTr("Visualisation (F)")
                onClicked: root.stageRequested(false)
            }
            IconButton {
                icon: "link"
                enabled: !!root.song.link
                tip: qsTr("Copy the link (Ctrl+Shift+C)")
                onClicked: App.copyLink(Player.trackId)
            }
            IconButton {
                icon: "edit"
                tip: qsTr("Edit metadata (Ctrl+E)")
                onClicked: root.editRequested(Player.trackId)
            }
            IconButton {
                id: more

                icon: "more"
                tip: qsTr("More options")
                onClicked: root.menu.openFor(Player.trackId, more)
            }
        }

        SeekBar {
            id: seek

            Layout.fillWidth: true
            Layout.topMargin: 14
            enabled: !root.empty
            subject: Player.trackId
            value: root.position
            to: Math.max(0.1, Player.duration)
            wheelStep: 5
            onMoved: value => Player.seek(value)
            onStepped: delta => Player.seek(root.position + delta)
        }
        Item {
            Layout.fillWidth: true
            implicitHeight: 18

            Label {
                text: App.time(seek.preview)
                color: Theme.dim
                font.pixelSize: 13
                font.features: {
                    "tnum": 1
                }
            }
            MiniStrip {
                anchors.centerIn: parent
                width: Math.min(parent.width - 130, 260)
                height: 18
            }
            Label {
                anchors.right: parent.right
                text: App.time(Player.duration)
                color: Theme.dim
                font.pixelSize: 13
                font.features: {
                    "tnum": 1
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10
            Layout.maximumWidth: 380
            Layout.fillWidth: true

            IconButton {
                icon: "shuffle"
                checked: Queue.shuffled
                color: checked ? Theme.accent : Theme.text
                tip: checked ? qsTr("Turn off shuffle") : qsTr("Shuffle")
                onClicked: Queue.shuffled = !Queue.shuffled
            }
            Item {
                Layout.fillWidth: true
            }
            IconButton {
                icon: "previous"
                size: 46
                iconSize: 22
                filled: true
                tip: qsTr("Previous")
                onClicked: Player.previous()
            }
            IconButton {
                icon: Player.playing ? "pause" : "play"
                size: 62
                iconSize: 28
                filled: true
                tip: Player.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
                onClicked: Player.toggle()
                Layout.leftMargin: 8
                Layout.rightMargin: 8
            }
            IconButton {
                icon: "next"
                size: 46
                iconSize: 22
                filled: true
                tip: qsTr("Next")
                onClicked: Player.next()
            }
            Item {
                Layout.fillWidth: true
            }
            IconButton {
                icon: Queue.repeat === Queue.One ? "repeat-one" : "repeat"
                checked: Queue.repeat !== Queue.Off
                color: checked ? Theme.accent : Theme.text
                tip: Queue.repeat === Queue.Off ? qsTr("Repeat the queue") : Queue.repeat === Queue.All ? qsTr("Repeat one song")
                                                                                                       : qsTr("Do not repeat")
                onClicked: Queue.repeat = Queue.repeat === Queue.Off ? Queue.All : Queue.repeat === Queue.All ? Queue.One : Queue.Off
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 14
            spacing: 4

            VolumeButton {}
            Item {
                id: upNext // and the way to the queue

                readonly property var song: App.details(Queue.nextTrack)

                Layout.fillWidth: true
                implicitHeight: 38
                opacity: root.empty ? 0 : 1
                enabled: !root.empty
                Accessible.role: Accessible.Button
                Accessible.name: nextText.text
                Accessible.onPressAction: root.queueRequested()

                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: Theme.hover
                    opacity: nextMouse.containsMouse ? 1 : 0
                }
                Label {
                    id: nextText

                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    horizontalAlignment: Text.AlignHCenter
                    text: upNext.song.title ? qsTr("Next: %1").arg(upNext.song.title) : qsTr("Queue")
                    color: Theme.dim
                    font.pixelSize: 13
                }
                MouseArea {
                    id: nextMouse

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.queueRequested()
                }
                Loader {
                    active: nextMouse.containsMouse && !!upNext.song.title
                    sourceComponent: Tip {
                        parent: upNext
                        text: qsTr("Show the queue")
                        visible: nextMouse.containsMouse && !nextMouse.pressed
                    }
                }
            }
            EqualizerButton {
                onClicked: root.soundRequested()
            }
        }
    }

    Component.onCompleted: refresh()
}
