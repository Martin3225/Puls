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
            options: [qsTr("Týden"), qsTr("Měsíc"), qsTr("Rok"), qsTr("Celkem")]
            current: stats.period
            onChosen: index => stats.period = index
        }
        Item {
            Layout.fillWidth: true
        }
        IconButton {
            icon: "back"
            tip: qsTr("Předchozí období")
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
            tip: qsTr("Další období")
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
            text: stats.hasPrevious ? qsTr("V tomhle období nic nehrálo") : qsTr("Statistiky se začnou počítat s první skladbou")
            font.weight: Font.Medium
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.dim
            font.pixelSize: 13
            text: qsTr("Jako přehrání se počítá skladba, ze které hrála aspoň polovina nebo čtyři minuty")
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
            text: stats.period === Statistics.Year ? qsTr("Tvůj rok %1").arg(stats.title) : qsTr("Tvůj %1").arg(stats.title)
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Label {
            x: 20
            y: 46
            text: qsTr("Přehled v pár obrázcích, hodí se i ke sdílení")
            color: Theme.dim
            font.pixelSize: 13
        }
        PillButton {
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Přehrát")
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
            name: qsTr("Hudba hrála")
        }
        NumberTile {
            value: stats.plays.toLocaleString(Qt.locale("cs_CZ"), "f", 0)
            name: qsTr("Přehrání")
        }
        NumberTile {
            value: stats.songs.toLocaleString(Qt.locale("cs_CZ"), "f", 0)
            name: qsTr("Různé skladby")
        }
        NumberTile {
            value: stats.period === Statistics.Week ? stats.artists : stats.longestStreak
            name: stats.period === Statistics.Week ? qsTr("Interpreti") : qsTr("Nejvíc dní v řadě")
        }
    }

    Section {
        title: stats.period === Statistics.Week || stats.period === Statistics.Month ? qsTr("Den po dni") : qsTr("Měsíc po měsíci")
        visible: !stats.empty

        BarChart {
            Layout.fillWidth: true
            Layout.topMargin: 12
            bars: stats.bars
        }
    }
    Section {
        title: qsTr("Kdy hudba hraje")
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
        title: qsTr("Nejhranější skladby")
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
                text: qsTr("Přehrát všechny")
                icon: "play"
                onClicked: stats.playTop(100)
            }
            PillButton {
                text: qsTr("Ukázat víc")
                visible: stats.topSongs.length > root.shownSongs
                onClicked: root.shownSongs = 50
            }
        }
    }
    Section {
        title: qsTr("Nejhranější interpreti")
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
