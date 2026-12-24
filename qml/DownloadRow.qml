import QtQuick
import QtQuick.Effects
import Puls

// One link that is being downloaded, or the heading of a playlist.
Item {
    id: root

    required property int number
    required property int status
    required property string title
    required property string detail
    required property string picture
    required property real progress
    required property bool isList
    required property bool inList
    required property double track
    required property string listLink
    readonly property bool working: status === Downloads.Waiting || status === Downloads.Looking || status === Downloads.Loading
    readonly property bool failed: status === Downloads.Failed

    width: ListView.view?.width ?? 0
    height: 66
    Accessible.role: Accessible.ListItem
    Accessible.name: title + ", " + detail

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
        color: Theme.text
        opacity: hover.hovered ? 0.08 : root.isList ? 0.05 : 0
    }
    Item {
        id: thumb

        x: root.inList ? 34 : 14
        anchors.verticalCenter: parent.verticalCenter
        width: 82
        height: 46

        Rectangle {
            anchors.fill: parent
            radius: 8
            color: Theme.card

            Icon {
                anchors.centerIn: parent
                name: root.isList ? "list" : "note"
                size: 20
                color: Theme.faint
            }
        }
        Image {
            id: image

            anchors.fill: parent
            source: root.isList ? "" : root.picture
            sourceSize.width: 240
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: false
            layer.enabled: status === Image.Ready
        }
        Rectangle {
            id: mask

            anchors.fill: parent
            radius: 8
            visible: false
            layer.enabled: image.status === Image.Ready
        }
        MultiEffect {
            anchors.fill: parent
            source: image
            maskEnabled: true
            maskSource: mask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1
            opacity: root.status === Downloads.Known || root.status === Downloads.Cancelled ? 0.5 : 1
            visible: image.status === Image.Ready
        }
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: buttons.left
        anchors.rightMargin: 12
        y: 13
        text: root.title
        font.weight: root.isList ? Font.DemiBold : Font.Medium
        color: root.status === Downloads.Known || root.status === Downloads.Cancelled ? Theme.dim : Theme.text
    }
    Label {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: buttons.left
        anchors.rightMargin: 12
        y: 34
        text: root.detail
        color: root.failed ? Theme.danger : Theme.dim
        font.pixelSize: 13
        font.features: {
            "tnum": 1
        }
    }
    Rectangle {
        anchors.left: thumb.right
        anchors.leftMargin: 14
        anchors.right: buttons.left
        anchors.rightMargin: 12
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        height: 3
        radius: 1.5
        color: Theme.line
        visible: root.progress >= 0

        Rectangle {
            width: parent.width * Math.max(0, root.progress)
            height: parent.height
            radius: 1.5
            color: Theme.accent
        }
    }
    Row {
        id: buttons

        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        PillButton {
            text: qsTr("Stáhnout všechny")
            strong: true
            visible: root.status === Downloads.Asking && root.isList
            onClicked: Downloads.accept(root.number)
        }
        PillButton {
            text: qsTr("Stáhnout přesto")
            visible: root.status === Downloads.Known && hover.hovered
            onClicked: Downloads.accept(root.number)
        }
        PillButton {
            text: qsTr("Celý playlist")
            icon: "download"
            visible: root.listLink && !buttons.busyWithOthers
            onClicked: Downloads.addList(root.number)
        }
        IconButton {
            icon: "play"
            tip: qsTr("Přehrát")
            visible: root.track > 0
            onClicked: Player.playTracks([root.track], 0)
        }
        IconButton {
            icon: "refresh"
            tip: qsTr("Zkusit znovu")
            visible: root.failed || root.status === Downloads.Cancelled
            onClicked: Downloads.retry(root.number)
        }
        IconButton {
            icon: "close"
            tip: root.isList ? qsTr("Zrušit celý playlist") : qsTr("Zrušit")
            visible: root.working || root.status === Downloads.Asking
            onClicked: Downloads.cancel(root.number)
        }

        readonly property bool busyWithOthers: root.status === Downloads.Known && hover.hovered && root.width < 640
    }
}
