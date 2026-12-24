import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Puls

// What is going to play, exactly in this order.
ColumnLayout {
    id: root

    required property SongMenu menu

    spacing: 0

    function revealCurrent() {
        if (Queue.currentIndex >= 0)
            view.positionViewAtIndex(Math.max(0, Queue.currentIndex - 1), ListView.Beginning);
    }
    Component.onCompleted: Qt.callLater(revealCurrent)

    PageHeader {
        Layout.fillWidth: true
        title: qsTr("Fronta")
        subtitle: Queue.count === 0 ? qsTr("Prázdná") : Queue.currentIndex >= 0 ? qsTr("%1. z %2").arg(Queue.currentIndex + 1).arg(Queue.count)
                                                                                : App.songs(Queue.count)

        IconButton {
            icon: "shuffle"
            checked: Queue.shuffled
            color: checked ? Theme.accent : Theme.text
            tip: checked ? qsTr("Vrátit původní pořadí") : qsTr("Zamíchat zbytek")
            onClicked: Queue.shuffled = !Queue.shuffled
        }
        IconButton {
            icon: "trash"
            tip: qsTr("Vyprázdnit, nechat jen to, co hraje")
            enabled: Queue.count > 1
            onClicked: Queue.clearOthers()
        }
    }
    ListView {
        id: view

        property int draggedRow: -1

        Layout.fillWidth: true
        Layout.fillHeight: true
        bottomMargin: 12
        cacheBuffer: 600
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        clip: true
        model: Queue
        delegate: SongRow {
            id: row

            current: index === Queue.currentIndex
            played: index < Queue.currentIndex
            menu: root.menu
            movable: true
            showDate: false
            onActivated: {
                if (current)
                    Player.toggle();
                else
                    Player.playRow(index);
            }
            onRemoveRequested: Queue.removeAt(index)
            onGripDragged: y => {
                const target = view.indexAt(10, mapToItem(view.contentItem, 0, y).y);
                if (target >= 0 && target !== index)
                    Queue.move(index, target);
            }
        }
        move: Transition {
            NumberAnimation {
                property: "y"
                duration: 160
                easing.type: Easing.OutCubic
            }
        }
        moveDisplaced: Transition {
            NumberAnimation {
                property: "y"
                duration: 160
                easing.type: Easing.OutCubic
            }
        }
        removeDisplaced: Transition {
            NumberAnimation {
                property: "y"
                duration: 160
                easing.type: Easing.OutCubic
            }
        }
        ScrollBar.vertical: SlimScroll {}

        SmoothWheel {
            flick: view
            step: 150
        }
        Label {
            anchors.centerIn: parent
            text: qsTr("Pusť skladbu a tady uvidíš, co přijde po ní")
            color: Theme.dim
            visible: Queue.count === 0
        }
    }
}
