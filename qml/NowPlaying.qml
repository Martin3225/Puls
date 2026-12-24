import QtQuick
import QtQuick.Layouts
import Puls

// The right side of the window: cover, title, progress and controls.
Item {
    id: root

    required property Window window
    required property SongMenu menu
    property bool folded: false
    property var song: App.details(Player.trackId)
    property real position: 0
    readonly property bool empty: Player.trackId === 0

    signal foldRequested
    signal queueRequested
    signal editRequested(double track)
    signal stageRequested(bool video)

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
        tip: qsTr("Zpět do knihovny")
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
                pulse: Settings.pulse ? Visualizer.bass : 0
            }
            MouseArea {
                anchors.centerIn: parent
                width: cover.shownWidth
                height: cover.shownHeight
                cursorShape: Qt.PointingHandCursor
                enabled: !root.empty
                onClicked: root.stageRequested(false)
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 22
            horizontalAlignment: Text.AlignHCenter
            text: root.empty ? qsTr("Nic nehraje") : root.song.title ?? ""
            font.pixelSize: 21
            font.weight: Font.DemiBold
            maximumLineCount: 2
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 5
            horizontalAlignment: Text.AlignHCenter
            text: root.empty ? qsTr("Vyber skladbu vlevo") : root.song.artist || root.song.album || root.song.folder || qsTr("Neznámý interpret")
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
                tip: root.song.favorite ? qsTr("Odebrat z oblíbených") : qsTr("Oblíbená")
                onClicked: Library.setFavorite(Player.trackId, !root.song.favorite)
            }
            IconButton {
                icon: "video"
                enabled: !!root.song.youtubeId
                tip: qsTr("Přehrát video (V)")
                onClicked: root.stageRequested(true)
            }
            IconButton {
                icon: "wave"
                tip: qsTr("Vizualizace (F)")
                onClicked: root.stageRequested(false)
            }
            IconButton {
                icon: "link"
                enabled: !!root.song.link
                tip: qsTr("Zkopírovat odkaz (Ctrl+Shift+C)")
                onClicked: App.copyLink(Player.trackId)
            }
            IconButton {
                icon: "edit"
                tip: qsTr("Upravit metadata (Ctrl+E)")
                onClicked: root.editRequested(Player.trackId)
            }
            IconButton {
                id: more

                icon: "more"
                tip: qsTr("Další možnosti")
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
                tip: checked ? qsTr("Vypnout náhodné pořadí") : qsTr("Náhodné pořadí")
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
                tip: qsTr("Předchozí")
                onClicked: Player.previous()
            }
            IconButton {
                icon: Player.playing ? "pause" : "play"
                size: 62
                iconSize: 28
                filled: true
                tip: Player.playing ? qsTr("Pozastavit (mezerník)") : qsTr("Přehrát (mezerník)")
                onClicked: Player.toggle()
                Layout.leftMargin: 8
                Layout.rightMargin: 8
            }
            IconButton {
                icon: "next"
                size: 46
                iconSize: 22
                filled: true
                tip: qsTr("Další")
                onClicked: Player.next()
            }
            Item {
                Layout.fillWidth: true
            }
            IconButton {
                icon: Queue.repeat === Queue.One ? "repeat-one" : "repeat"
                checked: Queue.repeat !== Queue.Off
                color: checked ? Theme.accent : Theme.text
                tip: Queue.repeat === Queue.Off ? qsTr("Opakovat frontu") : Queue.repeat === Queue.All ? qsTr("Opakovat jednu skladbu")
                                                                                                       : qsTr("Neopakovat")
                onClicked: Queue.repeat = Queue.repeat === Queue.Off ? Queue.All : Queue.repeat === Queue.All ? Queue.One : Queue.Off
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 14
            spacing: 4

            VolumeButton {}
            Item {
                id: upNext

                readonly property var song: App.details(Queue.nextTrack)

                Layout.fillWidth: true
                implicitHeight: 38
                opacity: !root.empty && song.title ? 1 : 0
                enabled: opacity > 0

                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: Theme.hover
                    opacity: nextMouse.containsMouse ? 1 : 0
                }
                Label {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Další: %1").arg(upNext.song.title ?? "")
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
            }
            IconButton {
                icon: "queue"
                tip: qsTr("Fronta")
                onClicked: root.queueRequested()
            }
        }
    }

    Component.onCompleted: refresh()
}
