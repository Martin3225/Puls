import QtQuick

// A wheel that sets a value by whole steps, which a finely divided wheel reports in small parts.
WheelHandler {
    property int rest: 0 // of a step, in the units of the wheel: 120 make one

    signal stepped(int steps)

    target: null
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    onWheel: event => {
        const angle = event.angleDelta.y;
        rest = (rest * angle < 0 ? 0 : rest) + angle;
        const steps = Math.trunc(rest / 120);
        rest -= steps * 120;
        if (steps !== 0)
            stepped(steps);
    }
}
