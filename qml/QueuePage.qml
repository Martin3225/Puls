import QtQuick
import QtQuick.Controls.Basic
import Puls

// What is going to play, exactly in this order.
Item {
    id: root

    required property SongMenu menu
    property int lastRow: -1
    property int marked: -1 // the row chosen by the keyboard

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
    // The keyboard, see LibraryPane.
    function press(key: int, typing: bool): bool {
        view.forceLayout();
        const sight = Math.ceil((view.contentY - view.originY + header.shown) / 62 - 0.1);
        const start = sees(Queue.currentIndex) ? Queue.currentIndex : Math.max(0, Math.min(Queue.count - 1, sight));
        const next = steps.follow(key, marked, start, typing);
        if (next === null)
            return false;
        if (next !== marked)
            mark(next);
        return true;
    }
    function mark(row: int) {
        marked = row;
        const top = Math.max(0, row) * 62 + view.originY;
        wheel.uncover(top - header.inset, top + 62 + 12);
    }
    function activate(row: int) {
        if (row === Queue.currentIndex)
            Player.toggle();
        else
            Player.playRow(row);
    }
    function accept() {
        if (marked >= 0)
            activate(marked);
    }
    function chosen(): double {
        return marked >= 0 ? Queue.trackAt(marked) : 0;
    }
    function openMenu() {
        if (marked >= 0)
            menu.openAt(chosen(), view.itemAtIndex(marked) ?? root, 110, 40);
    }
    function unmark() {
        marked = -1;
    }
    function goBack() {
        unmark();
    }
    function showCurrent(): bool {
        if (Queue.currentIndex < 0)
            return false;
        marked = Queue.currentIndex;
        wheel.travelTo(placeOfCurrent());
        return true;
    }
    function removeMarked() {
        if (marked < 0)
            return;
        Queue.removeAt(marked);
        marked = Math.min(marked, Queue.count - 1);
    }
    function moveMarked(by: int) {
        const target = marked + by;
        if (marked < 0 || target < 0 || target >= Queue.count)
            return;
        Queue.move(marked, target);
        mark(target);
    }
    // Whenever the page is opened, not only for the first time.
    onVisibleChanged: {
        unmark();
        if (visible)
            Qt.callLater(revealCurrent);
    }

    Steps {
        id: steps

        parts: [Queue.count]
        page: Math.max(1, Math.floor((view.height - header.inset) / 62))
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
            if (root.visible && followed && !hover.hovered && root.marked < 0)
                Qt.callLater(() => wheel.travelTo(root.placeOfCurrent()));
        }
        function onModelReset() {
            root.unmark(); // other songs or in another order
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
            marked: index === root.marked
            menu: root.menu
            movable: true
            showDate: false
            onActivated: root.activate(index)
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
