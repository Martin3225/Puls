import QtQuick
import QtQuick.Effects
import Puls

// A year or a month told in a few moving pictures. The last one can be saved.
Item {
    id: root

    required property Window window
    property bool open: false
    property int card: 0
    property bool held: false
    readonly property bool yearly: stats.period === Statistics.Year
    readonly property real unit: Math.min(width / 1180, height / 740)
    readonly property var cards: {
        const list = ["intro", "time"];
        if (stats.topSongs.length > 0)
            list.push("song");
        if (stats.topSongs.length >= 3)
            list.push("songs");
        if (stats.topArtists.length >= 3)
            list.push("artists");
        if (stats.activeDays >= 3)
            list.push("when");
        if (stats.added > 0)
            list.push("fresh");
        list.push("summary");
        return list;
    }
    readonly property bool last: card === cards.length - 1

    function show(period: int, day: string) {
        stats.period = period;
        stats.day = day;
        card = 0;
        held = false;
        open = true;
        clock.restart();
    }
    function close() {
        open = false;
    }
    function go(step: int) {
        const next = card + step;
        if (next >= 0 && next < cards.length) {
            card = next;
            clock.restart();
        }
    }
    function coverOf(index: int): string {
        const songs = stats.topSongs;
        return songs.length > 0 ? songs[index % songs.length].cover : "";
    }

    opacity: open ? 1 : 0
    visible: opacity > 0

    Behavior on opacity {
        NumberAnimation {
            duration: 300
            easing.type: Easing.InOutQuad
        }
    }

    Statistics {
        id: stats

        active: root.open
        period: Statistics.Year
    }
    NumberAnimation {
        id: clock

        target: progress
        property: "value"
        from: 0
        to: 1
        duration: 7000
        paused: running && (root.held || !App.visible)
        onFinished: {
            if (!root.last)
                root.go(1);
        }
    }
    QtObject {
        id: progress

        property real value: 0
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.corner
        color: "#121317"
    }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onPressed: root.held = true
        onReleased: root.held = false
        onCanceled: root.held = false
        onClicked: event => root.go(event.x < width * 0.3 ? -1 : 1)
        onWheel: {}
    }

    // --- parts of the cards ---
    component Card: Item {
        id: card

        property bool active: false
        property string cover
        property real dim: 0.25
        property list<color> tint: ["#2b2350", "#0f1020"]
        property real shown: 0 // 0 to 1 after the card has come, for whatever wants to grow with it

        anchors.fill: parent

        onActiveChanged: {
            if (active) {
                shown = 0;
                growth.restart();
            }
        }
        Component.onCompleted: {
            if (active)
                growth.restart();
        }

        NumberAnimation {
            id: growth

            target: card
            property: "shown"
            from: 0
            to: 1
            duration: 1500
            easing.type: Easing.OutCubic
        }
        Blur {
            anchors.fill: parent
            cover: card.cover
            dim: card.dim
            radius: Theme.corner
        }
        // Covers are often nearly black, so every card brings some colour of its own.
        Rectangle {
            anchors.fill: parent
            radius: Theme.corner
            opacity: 0.62
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: card.tint[0]
                }
                GradientStop {
                    position: 1
                    color: card.tint[1]
                }
            }
        }
    }
    component Words: Label {
        property real size: 20

        color: "white"
        font.pixelSize: Math.max(10, Math.round(size * root.unit))
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
    }
    component Picture: Item {
        id: picture

        property string cover
        property real radius: 18

        height: Math.round(width * 9 / 16)

        RectangularShadow {
            anchors.fill: parent
            anchors.topMargin: 12
            radius: picture.radius
            blur: 44
            color: "#90000000"
        }
        Thumb {
            anchors.fill: parent
            cover: picture.cover
            radius: picture.radius
        }
    }

    // --- cards ---
    Component {
        id: introCard

        Card {
            id: intro

            cover: root.coverOf(0)
            tint: ["#4a2382", "#10102e"]

            Item {
                anchors.fill: parent
                layer.enabled: Theme.corner > 0
                layer.effect: ShaderEffect {
                    readonly property real corner: Theme.corner
                    readonly property size size: Qt.size(width, height)

                    vertexShader: "qrc:/shaders/quad.vert.qsb"
                    fragmentShader: "qrc:/shaders/cut.frag.qsb"
                }

                Grid {
                    anchors.centerIn: parent
                    columns: 4
                    spacing: 14 * root.unit
                    opacity: 0.32
                    layer.enabled: true
                    layer.smooth: true
                    rotation: -7
                    scale: 1.22 - 0.1 * intro.shown

                    Repeater {
                        model: 16

                        Thumb {
                            required property int index

                            width: root.width * 0.29
                            radius: 14
                            cover: root.coverOf(index)
                        }
                    }
                }
            }
            Column {
                anchors.centerIn: parent
                opacity: intro.shown
                scale: 0.94 + 0.06 * intro.shown

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 30
                    text: root.yearly ? qsTr("Tvůj rok") : qsTr("Tvůj měsíc")
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: root.yearly ? 190 : 104
                    font.weight: Font.Bold
                    text: stats.title
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 30
                    text: qsTr("v hudbě")
                }
            }
        }
    }
    Component {
        id: timeCard

        Card {
            id: time

            cover: root.coverOf(1)
            tint: ["#8a1f52", "#22103a"]

            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.height * 0.2
                spacing: 4 * root.unit

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 26
                    text: qsTr("Hudba ti hrála")
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 120
                    font.weight: Font.Bold
                    text: App.longTime(stats.seconds * time.shown)
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 22
                    opacity: time.shown
                    text: {
                        const days = stats.seconds / 86400;
                        if (days >= 1)
                            return qsTr("Celkem %1 bez jediné přestávky").arg(App.plural(Math.round(days), qsTr("den"), qsTr("dny"), qsTr("dní")));
                        return qsTr("%1 a %2").arg(App.plural(stats.plays, qsTr("přehrání"), qsTr("přehrání"), qsTr("přehrání")))
                                              .arg(App.plural(stats.songs, qsTr("různá skladba"), qsTr("různé skladby"), qsTr("různých skladeb")));
                    }
                }
            }
            BarChart {
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.height * 0.6
                width: Math.min(root.width * 0.72, 900)
                height: root.height * 0.28
                axis: false
                ink: "white"
                bars: stats.bars
                growth: 900
                grown: time.active
            }
        }
    }
    Component {
        id: songCard

        Card {
            id: song

            readonly property var best: stats.topSongs[0] ?? ({})

            cover: best.cover ?? ""
            tint: ["#30000000", "#60000000"]

            Column {
                anchors.centerIn: parent
                spacing: 22 * root.unit

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 26
                    text: root.yearly ? qsTr("Skladba roku") : qsTr("Skladba měsíce")
                }
                Picture {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(root.width * 0.62, root.height * 0.84)
                    cover: song.best.cover ?? ""
                    opacity: song.shown
                    scale: 0.86 + 0.14 * song.shown
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 4

                    Words {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(implicitWidth, root.width * 0.86)
                        size: 38
                        font.weight: Font.Bold
                        text: song.best.title ?? ""
                    }
                    Words {
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 22
                        opacity: 0.8
                        text: song.best.artist ?? ""
                    }
                    Words {
                        anchors.horizontalCenter: parent.horizontalCenter
                        topPadding: 10 * root.unit
                        size: 22
                        text: App.plural(Math.round((song.best.plays ?? 0) * song.shown), qsTr("přehrání"), qsTr("přehrání"), qsTr("přehrání")) + "  ·  "
                              + App.longTime(song.best.seconds ?? 0)
                    }
                }
            }
        }
    }
    component RankList: Column {
        id: list

        property var entries
        property bool artists: false
        property bool active: false

        spacing: 12 * root.unit

        Repeater {
            model: list.entries

            Item {
                id: line

                required property int index
                required property var modelData

                width: Math.min(root.width * 0.78, 860 * root.unit)
                height: 74 * root.unit

                Item {
                    id: content

                    width: parent.width
                    height: parent.height
                    opacity: list.active ? 1 : 0
                    x: list.active ? 0 : 70

                    Behavior on opacity {
                        SequentialAnimation {
                            PauseAnimation {
                                duration: 180 + line.index * 170
                            }
                            NumberAnimation {
                                duration: 420
                            }
                        }
                    }
                    Behavior on x {
                        SequentialAnimation {
                            PauseAnimation {
                                duration: 180 + line.index * 170
                            }
                            NumberAnimation {
                                duration: 520
                                easing.type: Easing.OutCubic
                            }
                        }
                    }
                    Words {
                        width: 50 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        size: 34
                        font.weight: Font.Bold
                        text: line.index + 1
                    }
                    Thumb {
                        id: thumb

                        x: 66 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        width: 124 * root.unit
                        radius: 10
                        cover: line.modelData.cover ?? ""
                    }
                    Words {
                        anchors.left: thumb.right
                        anchors.leftMargin: 20 * root.unit
                        anchors.right: count.left
                        anchors.rightMargin: 16
                        y: (list.artists ? 20 : 8) * root.unit
                        horizontalAlignment: Text.AlignLeft
                        size: 23
                        font.weight: Font.DemiBold
                        text: list.artists ? line.modelData.artist : line.modelData.title
                    }
                    Words {
                        anchors.left: thumb.right
                        anchors.leftMargin: 20 * root.unit
                        anchors.right: count.left
                        anchors.rightMargin: 16
                        y: 39 * root.unit
                        horizontalAlignment: Text.AlignLeft
                        size: 17
                        opacity: 0.75
                        text: line.modelData.artist ?? ""
                        visible: !list.artists
                    }
                    Words {
                        id: count

                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: 24
                        font.weight: Font.DemiBold
                        text: qsTr("%1×").arg(line.modelData.plays)
                    }
                }
            }
        }
    }
    Component {
        id: songsCard

        Card {
            id: songs

            cover: root.coverOf(1)
            tint: ["#1d4496", "#171040"]

            Column {
                anchors.centerIn: parent
                spacing: 30 * root.unit

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 34
                    font.weight: Font.Bold
                    text: qsTr("Nejhranější skladby")
                }
                RankList {
                    entries: stats.topSongs.slice(0, 5)
                    active: songs.active
                }
            }
        }
    }
    Component {
        id: artistsCard

        Card {
            id: artists

            cover: stats.topArtists[0]?.cover ?? ""
            tint: ["#0e6660", "#0b1c3a"]

            Column {
                anchors.centerIn: parent
                spacing: 30 * root.unit

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 34
                    font.weight: Font.Bold
                    text: qsTr("Nejhranější interpreti")
                }
                RankList {
                    entries: stats.topArtists.slice(0, 5)
                    active: artists.active
                    artists: true
                }
            }
        }
    }
    Component {
        id: whenCard

        Card {
            id: when

            cover: root.coverOf(2)
            tint: ["#5f2b92", "#141034"]

            Column {
                anchors.centerIn: parent
                spacing: 26 * root.unit

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 34
                    font.weight: Font.Bold
                    text: stats.busiest
                }
                HeatMap {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(root.width * 0.8, 940 * root.unit)
                    opacity: when.shown
                    source: stats
                    ink: "white"
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 22
                    opacity: when.shown
                    text: stats.longestStreak >= 2 ? qsTr("Nejvíc %1 v řadě s hudbou").arg(App.plural(stats.longestStreak, qsTr("den"), qsTr("dny"), qsTr("dní")))
                                                   : qsTr("S hudbou: %1").arg(App.plural(stats.activeDays, qsTr("den"), qsTr("dny"), qsTr("dní")))
                }
            }
        }
    }
    Component {
        id: freshCard

        Card {
            id: fresh

            readonly property var found: stats.discovery

            cover: found.cover ?? root.coverOf(3)
            tint: ["#93401a", "#2c1040"]

            Column {
                anchors.centerIn: parent
                spacing: 20 * root.unit

                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 92
                    font.weight: Font.Bold
                    text: Math.round(stats.added * fresh.shown).toLocaleString(Qt.locale("cs_CZ"), "f", 0)
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 24
                    text: App.plural(stats.added, qsTr("nová skladba v knihovně"), qsTr("nové skladby v knihovně"), qsTr("nových skladeb v knihovně"))
                             .replace(/^[\d\s]+/, "")
                }
                Picture {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(root.width * 0.44, root.height * 0.58)
                    cover: fresh.found.cover ?? ""
                    opacity: fresh.shown
                    visible: !!fresh.found.track
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(implicitWidth, root.width * 0.86)
                    size: 24
                    text: qsTr("Z nich nejvíc hrála %1").arg(fresh.found.title ?? "")
                    visible: !!fresh.found.track
                }
            }
        }
    }
    Component {
        id: summaryCard

        Card {
            id: summary

            cover: root.coverOf(0)
            tint: ["#3a2c70", "#0f1020"]

            Grid {
                readonly property bool wide: root.width > 760

                anchors.centerIn: parent
                columns: wide ? 2 : 1
                spacing: wide ? 48 * root.unit : 16
                horizontalItemAlignment: Grid.AlignHCenter
                verticalItemAlignment: Grid.AlignVCenter

                Item {
                    readonly property real factor: Math.min(root.height * (parent.wide ? 0.8 : 0.72) / poster.height, root.width * 0.92 / poster.width)

                    width: poster.width * factor
                    height: poster.height * factor

                    Poster {
                        id: poster

                        source: stats
                        yearly: root.yearly
                        scale: parent.factor
                        transformOrigin: Item.TopLeft
                    }
                }
                Grid {
                    columns: parent.wide ? 1 : 2
                    spacing: parent.wide ? 14 : 10

                    PillButton {
                        text: qsTr("Uložit obrázek")
                        icon: "save"
                        strong: true
                        onClicked: poster.save()
                    }
                    PillButton {
                        text: qsTr("Pustit nejhranější")
                        icon: "play"
                        onClicked: {
                            stats.playTop(50);
                            root.close();
                        }
                    }
                    PillButton {
                        text: qsTr("Ještě jednou")
                        icon: "restore"
                        onClicked: root.go(-root.card)
                    }
                    PillButton {
                        text: qsTr("Zavřít")
                        icon: "close"
                        onClicked: root.close()
                    }
                }
            }
        }
    }

    readonly property var parts: ({
            intro: introCard,
            time: timeCard,
            song: songCard,
            songs: songsCard,
            artists: artistsCard,
            when: whenCard,
            fresh: freshCard,
            summary: summaryCard
        })

    Repeater {
        model: root.visible ? root.cards : []

        Loader {
            id: loader

            required property int index
            required property string modelData
            readonly property bool current: index === root.card

            anchors.fill: parent
            // The next one is made ahead of time, so that the change is smooth.
            active: Math.abs(index - root.card) <= 1
            sourceComponent: root.parts[modelData]
            opacity: current ? 1 : 0
            visible: opacity > 0
            onLoaded: item.active = Qt.binding(() => loader.current)

            Behavior on opacity {
                NumberAnimation {
                    duration: 450
                    easing.type: Easing.InOutQuad
                }
            }
        }
    }

    Row {
        id: segments

        x: 24
        y: 20
        width: parent.width - 48 - close.width - 12
        spacing: 6

        Repeater {
            model: root.cards.length

            Rectangle {
                required property int index

                width: (segments.width - (root.cards.length - 1) * segments.spacing) / root.cards.length
                height: 4
                radius: 2
                color: "#40ffffff"

                Rectangle {
                    width: parent.width * (parent.index < root.card ? 1 : parent.index === root.card ? progress.value : 0)
                    height: parent.height
                    radius: 2
                    color: "white"
                }
            }
        }
    }
    IconButton {
        id: close

        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        icon: "close"
        tip: qsTr("Zavřít (Esc)")
        color: "white"
        fill: "white"
        onClicked: root.close()
    }

    Shortcut {
        sequence: "Right"
        enabled: root.open
        onActivated: root.go(1)
    }
    Shortcut {
        sequence: "Left"
        enabled: root.open
        onActivated: root.go(-1)
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.open
        onActivated: root.close()
    }
}
