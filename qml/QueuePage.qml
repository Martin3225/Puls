import QtQuick
import QtQuick.Controls.Basic
import Puls

// What is going to play, exactly in this order.
Item {
    id: root

    required property SongMenu menu
    property int lastRow: -1

    function sees(row: int): bool {
        const y = view.originY + row * 62 - view.contentY;
        return row >= 0 && y + 62 > header.shown && y < view.height;
    }
    // The song that plays goes to the top, with the one before it still in sight.
    function placeOfCurrent(): real {
        return view.originY + (Queue.currentIndex - 1) * 62 - header.inset;
    }
    function revealCurrent() {
        if (Queue.currentIndex >= 0 && visible)
            view.contentY = wheel.bounded(placeOfCurrent());
    }
    // Whenever the page is opened, not only for the first time.
    onVisibleChanged: {
        if (visible)
            Qt.callLater(revealCurrent);
    }
    Component.onCompleted: {
        lastRow = Queue.currentIndex;
        Qt.callLater(revealCurrent);
    }

    // The list goes on with the music unless somebody is just looking at another part of it.
    Connections {
        target: Queue

        function onCurrentIndexChanged() {
            const followed = root.sees(root.lastRow);
            root.lastRow = Queue.currentIndex;
            if (root.visible && followed && !hover.hovered)
                Qt.callLater(() => wheel.travelTo(root.placeOfCurrent()));
        }
    }
    HoverHandler {
        id: hover
    }

    HidingHeader {
        id: header

        flick: view
        pinned: true

        PageHeader {
            width: parent.width
            title: qsTr("Queue")
            subtitle: Queue.count === 0 ? qsTr("Empty") : Queue.currentIndex >= 0 ? qsTr("%1 of %2").arg(Queue.currentIndex + 1).arg(Queue.count)
                                                                                    : App.songs(Queue.count)

            IconButton {
                icon: "shuffle"
                checked: Queue.shuffled
                color: checked ? Theme.accent : Theme.text
                tip: checked ? qsTr("Restore the original order") : qsTr("Shuffle the rest")
                onClicked: Queue.shuffled = !Queue.shuffled
            }
            IconButton {
                icon: "trash"
                tip: qsTr("Clear everything except what is playing")
                enabled: Queue.count > 1
                onClicked: Queue.clearOthers()
            }
        }
    }
    ListView {
        id: view

        property int draggedRow: -1

        anchors.fill: parent
        topMargin: header.inset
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
        ScrollBar.vertical: SlimScroll {
            inset: header.shown
        }

        SmoothWheel {
            id: wheel

            flick: view
            step: 150
        }
        Label {
            anchors.centerIn: parent
            text: qsTr("Play a song and you will see here what comes after it")
            color: Theme.dim
            visible: Queue.count === 0
        }
    }
    JumpButton {
        id: jump

        flick: view
        row: Queue.currentIndex
        inset: header.shown
        wanted: hover.hovered
        onClicked: wheel.travelTo(root.placeOfCurrent())
    }
}
