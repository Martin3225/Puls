import QtQuick

// Mouse wheel scrolling that glides at the full refresh rate of the screen. Touchpads report
// real movement and are left to the Flickable.
WheelHandler {
    id: root

    required property Flickable flick
    property real step: 130

    target: null
    acceptedDevices: PointerDevice.Mouse
    onWheel: event => {
        const low = flick.originY - flick.topMargin;
        const high = Math.max(low, flick.originY + flick.contentHeight - flick.height + flick.bottomMargin);
        const start = glide.running ? glide.to : flick.contentY;
        glide.stop();
        glide.from = flick.contentY;
        glide.to = Math.max(low, Math.min(high, start - event.angleDelta.y / 120 * step));
        glide.start();
    }

    readonly property NumberAnimation glide: NumberAnimation {
        target: root.flick
        property: "contentY"
        duration: 280
        easing.type: Easing.OutCubic
    }
}
