import QtQuick

Item {
    id: root

    property real value: 0
    property real to: 1
    property real wheelStep: 0
    property bool showKnob: true
    property color groove: Theme.text
    property var subject // whose value it is; when that changes, a drag in progress is called off
    readonly property bool dragging: mouse.pressed && !mouse.cancelled
    readonly property real preview: dragging ? mouse.wanted : value

    signal moved(real value)
    signal stepped(real delta)

    implicitHeight: 26
    onSubjectChanged: mouse.cancelled = mouse.pressed

    readonly property real fraction: to > 0 ? Math.max(0, Math.min(1, preview / to)) : 0

    Rectangle {
        id: track

        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: mouse.containsMouse || root.dragging ? 6 : 4
        radius: height / 2
        color: root.groove
        opacity: 0.18
    }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(height, root.fraction * parent.width)
        height: track.height
        radius: height / 2
        color: Theme.accent
        visible: root.fraction > 0
    }
    Rectangle {
        x: root.fraction * (parent.width - width)
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        radius: 8
        color: "white"
        border.width: Theme.dark ? 0 : 1
        border.color: "#22000000"
        scale: root.dragging ? 1.2 : 1
        visible: root.showKnob || mouse.containsMouse || root.dragging

        Behavior on scale {
            NumberAnimation {
                duration: Theme.quick
            }
        }
    }
    MouseArea {
        id: mouse

        property real wanted: 0
        property bool cancelled: false

        function follow(x: real) {
            wanted = Math.max(0, Math.min(1, x / width)) * root.to;
        }

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        onPressed: event => {
            cancelled = false;
            follow(event.x);
        }
        onPositionChanged: event => {
            if (pressed)
                follow(event.x);
        }
        onReleased: {
            if (!cancelled)
                root.moved(wanted);
        }
        onWheel: wheel => {
            if (root.wheelStep > 0)
                root.stepped(Math.sign(wheel.angleDelta.y) * root.wheelStep);
        }
    }
}
