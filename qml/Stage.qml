import QtQuick
import Puls

// The whole window for the eyes: the cover in the light of the spectrum, a black hole, or the video
// that belongs to the song.
Item {
    id: root

    required property Window window
    property var song: App.details(Player.trackId)
    property bool open: false
    property bool video: false
    property bool videoFills: false
    property bool controls: true
    readonly property bool holeShown: !video && Settings.stageStyle === 1

    function show(withVideo: bool) {
        video = withVideo;
        open = true;
        wake();
        forceActiveFocus();
    }
    function close() {
        open = false;
        if (window.visibility === Window.FullScreen)
            leaveFullScreen();
    }
    function toggleFullScreen() {
        if (window.visibility === Window.FullScreen)
            leaveFullScreen();
        else
            enterFullScreen();
    }
    function enterFullScreen() {
        wasMaximized = window.visibility === Window.Maximized;
        window.showFullScreen();
    }
    function leaveFullScreen() {
        if (wasMaximized)
            window.showMaximized();
        else
            window.showNormal();
    }
    function wake() {
        controls = true;
        sleep.restart();
    }
    function refresh() {
        song = App.details(Player.trackId);
    }

    property bool wasMaximized: false

    opacity: open ? 1 : 0
    visible: opacity > 0
    onOpenChanged: {
        Visualizer.detailed = open && !video;
        if (!open)
            video = false;
    }
    onVideoChanged: Visualizer.detailed = open && !video

    Behavior on opacity {
        NumberAnimation {
            duration: 260
            easing.type: Easing.InOutQuad
        }
    }
    Binding {
        target: App
        property: "screenOn"
        value: root.open && Player.playing && App.visible && root.window.visibility === Window.FullScreen
    }
    Connections {
        target: Player
        function onTrackChanged() {
            root.refresh();
        }
    }
    Timer {
        id: sleep
        interval: 2600
        onTriggered: {
            if (!bar.hovered && !seek.dragging)
                root.controls = false;
        }
    }

    Backdrop {
        anchors.fill: parent
        radius: Theme.corner
        pulse: root.video ? 0 : Visualizer.bass
        dim: 0.45
        visible: !root.holeShown
    }
    Loader {
        anchors.fill: parent
        active: root.visible && root.holeShown
        sourceComponent: ShaderEffect {
            readonly property real bass: Visualizer.bass
            readonly property real treble: Visualizer.treble
            readonly property real time: Visualizer.time
            readonly property real corner: Theme.corner
            readonly property size size: Qt.size(width, height)
            readonly property color ink: Artwork.accent
            readonly property matrix4x4 bands0: Visualizer.bands0
            readonly property matrix4x4 bands1: Visualizer.bands1
            readonly property matrix4x4 bands2: Visualizer.bands2
            readonly property matrix4x4 bands3: Visualizer.bands3

            blending: root.opacity < 1 || corner > 0
            vertexShader: "qrc:/shaders/quad.vert.qsb"
            fragmentShader: "qrc:/shaders/gargantua.frag.qsb"
        }
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: root.controls ? Qt.ArrowCursor : Qt.BlankCursor
        onPositionChanged: root.wake()
        onClicked: root.wake()
        onDoubleClicked: root.toggleFullScreen()
    }

    // --- cover with the spectrum around it ---
    Loader {
        anchors.fill: parent
        active: root.visible && !root.video && !root.holeShown
        sourceComponent: Item {
            ShaderEffect {
                readonly property real beat: 1 + 0.035 * Visualizer.bass
                readonly property real corner: Theme.corner
                readonly property size size: Qt.size(width, height)
                readonly property size cover: Qt.size(coverView.shownWidth / 2 * beat, coverView.shownHeight / 2 * beat)
                readonly property point centre: Qt.point(coverView.x + coverView.width / 2, coverView.y + coverView.height / 2)
                readonly property real radius: coverView.radius * beat
                readonly property real bass: Visualizer.bass
                readonly property real treble: Visualizer.treble
                readonly property real time: Visualizer.time
                readonly property real reach: Math.min(width, height) * 0.15
                readonly property color ink: Theme.accent
                readonly property matrix4x4 bands0: Visualizer.bands0
                readonly property matrix4x4 bands1: Visualizer.bands1
                readonly property matrix4x4 bands2: Visualizer.bands2
                readonly property matrix4x4 bands3: Visualizer.bands3

                anchors.fill: parent
                vertexShader: "qrc:/shaders/quad.vert.qsb"
                fragmentShader: "qrc:/shaders/aura.frag.qsb"
            }
            CoverView {
                id: coverView

                anchors.centerIn: parent
                anchors.verticalCenterOffset: -root.height * 0.03
                width: Math.min(root.width * 0.56, root.height * 0.94)
                height: root.height * 0.5
                radius: 22
                pulse: Visualizer.bass
            }
        }
    }

    // --- video ---
    Loader {
        id: videoLoader

        anchors.fill: parent
        active: root.visible && root.video
        sourceComponent: Item {
            Rectangle {
                anchors.fill: parent
                radius: Theme.corner
                color: "black"
                visible: root.videoFills && player.ready
            }
            VideoItem {
                id: player

                readonly property real frame: root.videoFills ? 1 : 0.8

                anchors.centerIn: parent
                width: Math.min(root.width * frame, root.height * frame * aspect)
                height: width / aspect
                videoId: root.song.youtubeId ?? ""
                opacity: ready ? 1 : 0

                Behavior on opacity {
                    NumberAnimation {
                        duration: 350
                    }
                }
            }
            CoverView {
                anchors.centerIn: parent
                width: root.width * 0.8
                height: root.height * 0.62
                visible: opacity > 0
                opacity: player.ready ? 0 : 0.55

                Behavior on opacity {
                    NumberAnimation {
                        duration: 350
                    }
                }
            }
            Rectangle {
                anchors.centerIn: parent
                width: Math.min(notice.implicitWidth + 44, root.width - 60)
                height: notice.height + 26
                radius: 20
                color: "#cc000000"
                visible: !player.ready

                Label {
                    id: notice

                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, root.width - 104)
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: "white"
                    text: !root.song.youtubeId ? qsTr("Tahle skladba v sobě nemá odkaz na video") : player.error || qsTr("Načítám video…")
                }
            }
        }
    }

    // --- controls ---
    Item {
        anchors.fill: parent
        opacity: root.controls ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation {
                duration: 300
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 190
            bottomLeftRadius: Theme.corner
            bottomRightRadius: Theme.corner
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: "#00000000"
                }
                GradientStop {
                    position: 1
                    color: "#b0000000"
                }
            }
        }
        Row {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 8

            IconButton {
                icon: "wave"
                tip: root.video ? qsTr("Vizualizace") : Settings.stageStyle === 0 ? qsTr("Přepnout na černou díru") : qsTr("Přepnout na obal")
                color: "white"
                fill: "white"
                filled: true
                onClicked: {
                    if (root.video)
                        root.video = false;
                    else
                        Settings.stageStyle = 1 - Settings.stageStyle;
                }
            }
            IconButton {
                icon: "video"
                tip: root.video ? qsTr("Vypnout video (V)") : qsTr("Přehrát video (V)")
                color: "white"
                fill: "white"
                filled: true
                checked: root.video
                enabled: root.video || !!root.song.youtubeId
                onClicked: root.video = !root.video
            }
            IconButton {
                icon: "image"
                tip: root.videoFills ? qsTr("Zmenšit video") : qsTr("Video přes celé okno")
                color: "white"
                fill: "white"
                filled: true
                visible: root.video
                onClicked: root.videoFills = !root.videoFills
            }
            IconButton {
                icon: "fullscreen"
                tip: qsTr("Celá obrazovka (F11)")
                color: "white"
                fill: "white"
                filled: true
                onClicked: root.toggleFullScreen()
            }
            IconButton {
                icon: "close"
                tip: qsTr("Zavřít (Esc)")
                color: "white"
                fill: "white"
                filled: true
                onClicked: root.close()
            }
        }
        Item {
            id: bar

            readonly property bool hovered: barHover.hovered

            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width - 60, 1000)
            height: 112

            HoverHandler {
                id: barHover
                onHoveredChanged: root.wake()
            }
            Label {
                id: stageTitle

                width: parent.width - 170
                text: root.song.title ?? ""
                color: "white"
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Label {
                anchors.top: stageTitle.bottom
                anchors.topMargin: 2
                width: parent.width - 170
                text: root.song.shownArtist ?? ""
                color: "#c8ffffff"
                font.pixelSize: 15
            }
            Row {
                anchors.right: parent.right
                spacing: 6

                IconButton {
                    icon: "previous"
                    size: 44
                    color: "white"
                    fill: "white"
                    tip: qsTr("Předchozí")
                    onClicked: Player.previous()
                }
                IconButton {
                    icon: Player.playing ? "pause" : "play"
                    size: 50
                    iconSize: 26
                    color: "white"
                    fill: "white"
                    filled: true
                    tip: Player.playing ? qsTr("Pozastavit") : qsTr("Přehrát")
                    onClicked: Player.toggle()
                }
                IconButton {
                    icon: "next"
                    size: 44
                    color: "white"
                    fill: "white"
                    tip: qsTr("Další")
                    onClicked: Player.next()
                }
            }
            SeekBar {
                id: seek

                y: 62
                width: parent.width
                groove: "white"
                subject: Player.trackId
                to: Math.max(0.1, Player.duration)
                wheelStep: 5
                onMoved: value => {
                    Player.seek(value);
                    seek.value = value;
                }
                onStepped: delta => Player.seek(Player.position() + delta)

                Timer {
                    interval: 250
                    repeat: true
                    running: root.open && root.controls && App.visible
                    triggeredOnStart: true
                    onTriggered: seek.value = Player.position()
                }
            }
        }
    }
}
