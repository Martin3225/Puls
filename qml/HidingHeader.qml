import QtQuick
import Puls

// What stands above a list. It leaves as one scrolls down and is back as soon as one scrolls up. The
// list runs underneath it and only needs `inset` as its top margin, so nothing is laid out again.
Item {
    id: root

    property Flickable flick
    property bool pinned: false
    property bool led: false // the list goes after what the keyboard has marked, also at its beginning
    property real startsAt: 56 // y of the page in the window
    default property alias content: line.data
    readonly property real full: line.height
    readonly property real inset: full + 6
    readonly property real shown: full - gone
    property real gone: 0
    property real last: 0
    property bool atTop: true

    // Asked for, so it stays even while the list is still gliding down.
    function show() {
        held.restart();
        comeBack();
    }
    function comeBack() {
        settle.to = 0;
        settle.restart();
    }
    function follow() {
        const passed = flick.contentY - flick.originY + flick.topMargin;
        const moved = flick.contentY - last;
        last = flick.contentY;
        atTop = passed < 1;
        if (pinned || held.running)
            return;
        settle.stop();
        gone = Math.max(0, Math.min(full, passed, gone + moved));
        rest.restart();
    }

    z: 1
    width: parent?.width ?? 0
    height: shown
    onPinnedChanged: {
        if (pinned)
            comeBack();
    }
    onFlickChanged: {
        last = flick?.contentY ?? 0;
        gone = 0;
        atTop = true;
    }
    // A list that stands at its beginning has to stay there when the margin above it changes.
    onFullChanged: {
        gone = Math.min(gone, full);
        if (atTop && !led)
            Qt.callLater(() => {
                if (root.flick && !root.led)
                    root.flick.contentY = root.flick.originY - root.flick.topMargin;
            });
    }

    Connections {
        target: root.flick

        function onContentYChanged() {
            root.follow();
        }
    }
    Timer {
        id: held

        interval: 600
    }
    Timer {
        id: rest

        interval: 150
        onTriggered: {
            if (root.gone > 0 && root.gone < root.full) {
                const passed = root.flick.contentY - root.flick.originY + root.flick.topMargin;
                settle.to = root.gone > root.full / 2 && passed >= root.full ? root.full : 0;
                settle.restart();
            }
        }
    }
    NumberAnimation {
        id: settle

        target: root
        property: "gone"
        duration: 180
        easing.type: Easing.OutCubic
    }

    Veil {
        width: parent.width
        height: root.shown + soft
        startsAt: root.startsAt
    }
    Item {
        width: parent.width
        height: root.shown
        clip: root.gone > 0
        visible: root.gone === 0 || root.gone < root.full // an empty one too, hidden it could not grow

        MouseArea {
            anchors.fill: parent // the songs underneath are not to be clicked
        }
        MoveArea {
            anchors.fill: parent
        }
        Column {
            id: line

            y: -root.gone
            width: parent.width
            opacity: root.full > 0 ? root.shown / root.full : 1
        }
    }
}
