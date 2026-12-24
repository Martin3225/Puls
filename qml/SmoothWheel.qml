import QtQuick

// Mouse wheel scrolling that glides at the full refresh rate of the screen. On Wayland Qt calls every
// pointer a touchpad; fingers are known by the phases of their movement, which a wheel does not have.
WheelHandler {
    id: root

    required property Flickable flick
    property real step: 130
    property real goal: 0
    property real placed: 0 // where the glide has left the list; anywhere else means that somebody moved it
    property real pace: 0 // turns per second lately
    property real lastTurn: 0

    // Within the list and on a whole pixel of the screen.
    function bounded(y: real): real {
        const low = flick.originY - flick.topMargin;
        const high = Math.max(low, flick.originY + flick.contentHeight - flick.height + flick.bottomMargin);
        const ratio = flick.Screen.devicePixelRatio;
        return Math.max(low, Math.min(high, Math.round(y * ratio) / ratio));
    }
    function glideTo(y: real) {
        goal = bounded(y);
        if (!glide.running) {
            placed = flick.contentY;
            glide.start();
        }
    }
    // The same for a place that may be far away: most of the way is skipped.
    function travelTo(y: real) {
        const place = bounded(y);
        const farthest = 1.5 * flick.height;
        glide.stop();
        if (Math.abs(place - flick.contentY) > farthest)
            flick.contentY = place > flick.contentY ? place - farthest : place + farthest;
        glideTo(place);
    }

    target: null
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    onWheel: event => {
        if (event.phase !== Qt.NoScrollPhase) {
            flick.contentY = bounded(flick.contentY - event.pixelDelta.y); // as far as the fingers went
            return;
        }
        const turns = event.angleDelta.y / 120;
        if (turns === 0)
            return;
        const now = Date.now();
        pace = pace * Math.exp(Math.min(0, lastTurn - now) / 120) + Math.abs(turns) / 0.12;
        lastTurn = now;
        // A finger turns the wheel at most some twenty times a second. Only a wheel that spins freely
        // is faster, and then somebody wants to get far.
        const reach = step * Math.max(1, Math.min(5, 1 + (pace - 20) / 25));
        const onTheWay = glide.running && (goal - flick.contentY) * turns < 0;
        glideTo((onTheWay ? goal : flick.contentY) - turns * reach);
    }

    // Follows the goal wherever it moves, so a stream of small turns does not hold it back.
    readonly property FrameAnimation glide: FrameAnimation {
        onTriggered: {
            const flick = root.flick;
            if (Math.abs(flick.contentY - root.placed) > 1) {
                stop();
                return;
            }
            const place = root.bounded(root.goal);
            const left = place - flick.contentY;
            if (Math.abs(left) < 0.4) {
                flick.contentY = place;
                stop();
            } else {
                flick.contentY += left * (1 - Math.exp(-frameTime / 0.07));
            }
            root.placed = flick.contentY;
        }
    }
}
