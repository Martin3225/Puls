import QtQuick
import QtQuick.Layouts
import Puls

ScrollPage {
    id: root

    required property SongMenu menu
    property int shownSongs: 10

    signal recapRequested(int period, string day)
    signal artistRequested(string artist)

    Statistics {
        id: stats

        active: root.visible && App.visible
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Choice {
            options: [qsTr("Week"), qsTr("Month"), qsTr("Year"), qsTr("All time")]
            current: stats.period
            onChosen: index => stats.period = index
        }
        Item {
            Layout.fillWidth: true
        }
        IconButton {
            icon: "back"
            tip: qsTr("Previous period")
            enabled: stats.hasPrevious
            visible: stats.period !== Statistics.Everything
            onClicked: stats.previous()
        }
        Label {
            text: stats.title
            font.weight: Font.Medium
        }
        IconButton {
            icon: "forward"
            tip: qsTr("Next period")
            enabled: stats.hasNext
            visible: stats.period !== Statistics.Everything
            onClicked: stats.next()
        }
    }

    Column {
        Layout.fillWidth: true
        Layout.topMargin: 80
        spacing: 10
        visible: stats.empty

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: "stats"
            size: 40
            color: Theme.faint
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: stats.hasPrevious ? qsTr("Nothing played in this period") : qsTr("Statistics start with the first song")
            font.weight: Font.Medium
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.dim
            font.pixelSize: 13
            text: qsTr("A song counts as played after half of it or four minutes")
        }
    }

    Rectangle {
        id: banner

        Layout.fillWidth: true
        implicitHeight: 84
        radius: 16
        visible: !stats.empty && (stats.period === Statistics.Year || stats.period === Statistics.Month) && stats.plays >= 3
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop {
                position: 0
                color: Qt.alpha(Theme.accent, 0.42)
            }
            GradientStop {
                position: 1
                color: Qt.alpha(Theme.accent, 0.1)
            }
        }

        Label {
            x: 20
            y: 20
            text: stats.period === Statistics.Year ? qsTr("Your year %1").arg(stats.title) : qsTr("Your %1").arg(stats.title)
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Label {
            x: 20
            y: 46
            text: qsTr("An overview in a few pictures, good for sharing too")
            color: Theme.dim
            font.pixelSize: 13
        }
        PillButton {
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Play")
            icon: "play"
            strong: true
            onClicked: root.recapRequested(stats.period, stats.day)
        }
    }

    GridLayout {
        Layout.fillWidth: true
        columns: width > 560 ? 4 : 2
        columnSpacing: 10
        rowSpacing: 10
        visible: !stats.empty

        NumberTile {
            value: App.longTime(stats.seconds)
            name: qsTr("Music played")
        }
        NumberTile {
            value: stats.plays.toLocaleString(Qt.locale(), "f", 0)
            name: qsTr("Plays")
        }
        NumberTile {
            value: stats.songs.toLocaleString(Qt.locale(), "f", 0)
            name: qsTr("Different songs")
        }
        NumberTile {
            value: stats.period === Statistics.Week ? stats.artists : stats.longestStreak
            name: stats.period === Statistics.Week ? qsTr("Artists") : qsTr("Most days in a row")
        }
    }

    Section {
        title: stats.period === Statistics.Week || stats.period === Statistics.Month ? qsTr("Day by day") : qsTr("Month by month")
        visible: !stats.empty

        BarChart {
            Layout.fillWidth: true
            Layout.topMargin: 12
            bars: stats.bars
        }
    }
    Section {
        title: qsTr("When music plays")
        visible: !stats.empty

        Label {
            Layout.topMargin: 4
            text: stats.busiest
            font.weight: Font.Medium
        }
        HeatMap {
            Layout.fillWidth: true
            Layout.topMargin: 4
            source: stats
        }
    }
    Section {
        title: qsTr("Most played songs")
        visible: stats.topSongs.length > 0

        Repeater {
            model: stats.topSongs.slice(0, root.shownSongs)

            RankRow {
                onActivated: Player.playTracks([modelData.track], 0)
                onMenuRequested: (item, x, y) => root.menu.openAt(modelData.track, item, x, y)
            }
        }
        RowLayout {
            Layout.topMargin: 4

            PillButton {
                text: qsTr("Play all")
                icon: "play"
                onClicked: stats.playTop(100)
            }
            PillButton {
                text: qsTr("Show more")
                visible: stats.topSongs.length > root.shownSongs
                onClicked: root.shownSongs = 50
            }
        }
    }
    Section {
        title: qsTr("Most played artists")
        visible: stats.topArtists.length > 0

        Repeater {
            model: stats.topArtists.slice(0, 10)

            RankRow {
                artists: true
                onActivated: root.artistRequested(modelData.artist)
            }
        }
    }
}
