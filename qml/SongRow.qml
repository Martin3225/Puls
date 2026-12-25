import QtQuick
import Puls

Item {
    id: root

    required property int index
    required property double trackId
    required property string title
    required property string artist
    required property string cover
    required property bool favorite
    required property int duration
    required property int playCount
    required property double modified
    property bool current: trackId === Player.trackId
    property SongMenu menu
    property bool showPlays: false
    property bool showDate: true
    property bool movable: false
    property bool played: false
    property bool marked: false // by the keyboard

    signal activated
    signal removeRequested
    signal gripDragged(real y)
    signal gripReleased

    width: ListView.view?.width ?? 0
    height: 62
    Accessible.role: Accessible.ListItem
    Accessible.name: title + ", " + artist

    HoverHandler {
        id: hover
    }
    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        radius: 12
        color: root.current ? Qt.alpha(Theme.accent, 0.16) : Qt.alpha(Theme.text, 0.08)
        border.width: root.marked ? 2 : 0
        border.color: Theme.accent
        visible: root.current || root.marked || hover.hovered
    }
    Thumb {
        id: thumb

        x: 14
        anchors.verticalCenter: parent.verticalCenter
        width: 82
        cover: root.cover
        opacity: root.played ? 0.5 : 1
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: side.left
        anchors.rightMargin: 12
        y: 12
        text: root.title
        color: root.current ? Theme.accent : root.played ? Theme.faint : Theme.text
        font.weight: Font.Medium
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: side.left
        anchors.rightMargin: 12
        y: 33
        text: root.artist
        color: root.played ? Theme.faint : Theme.dim
        font.pixelSize: 13
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: event => {
            if (event.button === Qt.RightButton)
                root.menu.openAt(root.trackId, mouse, event.x, event.y);
            else
                root.activated();
        }
    }
    Row {
        id: side

        anchors.right: parent.right
        anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: root.current ? (Player.playing ? "wave" : "pause") : "heart-filled"
            size: 16
            color: root.current ? Theme.accent : Theme.faint
            visible: root.current || root.favorite
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: root.showPlays ? qsTr("%1×").arg(root.playCount) : App.date(root.modified)
            color: Theme.faint
            font.pixelSize: 13
            visible: !actions.visible && root.width > 520 && (root.showPlays || root.showDate)
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: 40
            horizontalAlignment: Text.AlignRight
            text: App.time(root.duration / 1000)
            color: Theme.dim
            font.pixelSize: 13
            font.features: {
                "tnum": 1
            }
            visible: !actions.visible
        }
        Row {
            id: actions

            anchors.verticalCenter: parent.verticalCenter
            visible: hover.hovered || grip.pressed

            IconButton {
                icon: "play-next"
                size: 34
                iconSize: 18
                tip: qsTr("Play next")
                visible: !root.movable
                onClicked: App.playNext(root.trackId)
            }
            IconButton {
                icon: "close"
                size: 34
                iconSize: 16
                tip: qsTr("Remove from the queue")
                visible: root.movable
                onClicked: root.removeRequested()
            }
            IconButton {
                id: more

                icon: "more"
                size: 34
                iconSize: 18
                tip: qsTr("More options")
                onClicked: root.menu.openFor(root.trackId, more)
            }
            Item {
                width: 34
                height: 34
                visible: root.movable

                Icon {
                    anchors.centerIn: parent
                    name: "grip"
                    size: 18
                    color: Theme.dim
                }
                MouseArea {
                    id: grip

                    anchors.fill: parent
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    preventStealing: true
                    onPositionChanged: event => root.gripDragged(mapToItem(root, event.x, event.y).y)
                    onReleased: root.gripReleased()
                    onCanceled: root.gripReleased()
                }
            }
        }
    }
}
