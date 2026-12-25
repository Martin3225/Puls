import QtQuick
import Puls

Item {
    id: root

    required property string key
    required property string name
    required property string note
    required property string iconName
    required property int songs
    required property list<string> covers
    required property bool own
    readonly property bool empty: songs === 0
    property bool marked: false // by the keyboard

    signal opened
    signal editRequested

    height: Math.round((width - 20) * 9 / 16) + 72
    opacity: empty ? 0.55 : 1
    Accessible.role: Accessible.ListItem
    Accessible.name: name

    HoverHandler {
        id: hover
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: 16
        color: Qt.alpha(Theme.text, 0.08)
        border.width: root.marked ? 2 : 0
        border.color: Theme.accent
        visible: root.marked || hover.hovered
    }
    Collage {
        id: pictures

        x: 10
        y: 10
        width: root.width - 20
        covers: root.covers
        visible: !root.empty
    }
    Rectangle {
        anchors.fill: pictures
        radius: 11
        color: Theme.card
        visible: root.empty

        Icon {
            anchors.centerIn: parent
            name: root.iconName
            size: 34
            color: Theme.faint
        }
    }
    Label {
        id: title

        anchors.left: pictures.left
        anchors.right: pictures.right
        anchors.top: pictures.bottom
        anchors.topMargin: 8
        text: root.name
        font.weight: Font.Medium
        font.pixelSize: 14
    }
    Label {
        anchors.left: pictures.left
        anchors.right: pictures.right
        anchors.top: title.bottom
        anchors.topMargin: 2
        text: root.empty ? qsTr("No songs yet") : root.note
        color: Theme.dim
        font.pixelSize: 12
        wrapMode: Text.Wrap
        maximumLineCount: 2
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: root.opened()
    }
    Rectangle {
        anchors.left: pictures.left
        anchors.bottom: pictures.bottom
        anchors.margins: 7
        width: count.implicitWidth + 16
        height: 22
        radius: 11
        color: "#a0000000"
        visible: !root.empty

        Label {
            id: count

            anchors.centerIn: parent
            text: root.songs
            color: "white"
            font.pixelSize: 12
            font.weight: Font.Medium
        }
    }
    Row {
        anchors.right: pictures.right
        anchors.bottom: pictures.bottom
        anchors.margins: 7
        spacing: 6
        visible: hover.hovered

        Repeater {
            model: root.own ? ["edit", "play"] : ["play"]

            Rectangle {
                required property string modelData

                width: 38
                height: 38
                radius: 19
                color: "#c0000000"
                visible: modelData !== "play" || !root.empty

                IconButton {
                    anchors.fill: parent
                    icon: parent.modelData
                    iconSize: 18
                    color: "white"
                    fill: "white"
                    tip: parent.modelData === "play" ? qsTr("Play now") : qsTr("Edit the rules")
                    onClicked: parent.modelData === "play" ? MixList.play(root.key) : root.editRequested()
                }
            }
        }
    }
}
