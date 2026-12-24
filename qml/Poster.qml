import QtQuick
import Puls

// The summary of a recap as one picture, 1080 by 1350 points.
Item {
    id: root

    required property Statistics source
    property bool yearly: true
    property real corner: 36

    function number(value: real): string {
        return value.toLocaleString(Qt.locale(), "f", 0);
    }
    function save() {
        const file = App.pictureFile("Puls " + source.title);
        corner = 0; // transparent corners turn black in some programs
        const ok = file && root.grabToImage(result => {
            corner = 36;
            if (result.saveToFile(file))
                App.notify(qsTr("Saved to %1").arg(file));
            else
                App.notify(qsTr("The picture cannot be saved to %1").arg(file));
        }, Qt.size(root.width, root.height));
        if (!ok) {
            corner = 36;
            App.notify(qsTr("The picture could not be made"));
        }
    }

    width: 1080
    height: 1350

    component Line: Label {
        color: "white"
        font.pixelSize: 30
    }

    Rectangle {
        anchors.fill: parent
        radius: root.corner
        color: "#121317"
    }
    Blur {
        anchors.fill: parent
        cover: root.source.topSongs[0]?.cover ?? ""
        dim: 0.2
        radius: root.corner
    }
    Rectangle {
        anchors.fill: parent
        radius: root.corner
        opacity: 0.6
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#5b2a86"
            }
            GradientStop {
                position: 1
                color: "#10102e"
            }
        }
    }
    Line {
        x: 72
        y: 64
        text: root.yearly ? qsTr("My year in music") : qsTr("My month in music")
        font.pixelSize: 34
        opacity: 0.85
    }
    Line {
        x: 68
        y: 104
        width: parent.width - 136
        text: root.source.title
        font.pixelSize: root.yearly ? 132 : 84
        font.weight: Font.Bold
    }
    Row {
        x: 72
        y: root.yearly ? 286 : 236
        spacing: 56

        Repeater {
            model: [[App.longTime(root.source.seconds), qsTr("of music")], [root.number(root.source.plays), qsTr("play(s)", "", root.source.plays)], [root.number(root.source.songs), qsTr("different song(s)", "", root.source.songs)]]

            Column {
                required property var modelData

                Line {
                    text: modelData[0]
                    font.pixelSize: 54
                    font.weight: Font.Bold
                }
                Line {
                    text: modelData[1]
                    font.pixelSize: 26
                    opacity: 0.8
                }
            }
        }
    }
    Column {
        x: 72
        y: 430
        width: 936
        spacing: 18

        Line {
            text: qsTr("Most played songs")
            font.weight: Font.DemiBold
            opacity: 0.85
        }
        Repeater {
            model: root.source.topSongs.slice(0, 5)

            Item {
                id: line

                required property int index
                required property var modelData

                width: 936
                height: 92

                Line {
                    width: 44
                    anchors.verticalCenter: parent.verticalCenter
                    text: line.index + 1
                    font.pixelSize: 38
                    font.weight: Font.Bold
                }
                Thumb {
                    id: thumb

                    x: 60
                    width: 163
                    radius: 14
                    cover: line.modelData.cover
                }
                Line {
                    anchors.left: thumb.right
                    anchors.leftMargin: 26
                    anchors.right: plays.left
                    anchors.rightMargin: 20
                    y: 8
                    text: line.modelData.title
                    font.weight: Font.DemiBold
                    font.pixelSize: 32
                }
                Line {
                    anchors.left: thumb.right
                    anchors.leftMargin: 26
                    anchors.right: plays.left
                    anchors.rightMargin: 20
                    y: 50
                    text: line.modelData.artist
                    font.pixelSize: 25
                    opacity: 0.75
                }
                Line {
                    id: plays

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("%1×").arg(line.modelData.plays)
                    font.pixelSize: 32
                }
            }
        }
    }
    Column {
        x: 72
        y: 1060
        width: 936
        spacing: 10

        Line {
            text: qsTr("Most played artists")
            font.weight: Font.DemiBold
            opacity: 0.85
        }
        Repeater {
            model: root.source.topArtists.slice(0, 3)

            Line {
                required property int index
                required property var modelData

                width: 936
                text: (index + 1) + ".  " + modelData.artist
                font.pixelSize: 36
                font.weight: Font.DemiBold
            }
        }
    }
    Line {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 48
        text: "Puls"
        font.pixelSize: 28
        opacity: 0.6
    }
}
