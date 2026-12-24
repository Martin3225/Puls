import QtQuick
import QtQuick.Shapes
import Puls

// The sliders of the equalizer and behind them the curve they make together.
Item {
    id: root

    readonly property var gains: SoundSettings.gains
    readonly property real most: SoundSettings.mostGain
    readonly property real column: width / Math.max(1, sliders.count)
    readonly property real head: 28 // room for the numbers
    readonly property real rail: height - head - 34
    readonly property var points: {
        const curve = SoundSettings.curve;
        const step = (width - column) / Math.max(1, curve.length - 1);
        return curve.map((gain, index) => Qt.point(column / 2 + index * step, place(gain)));
    }

    function place(gain: real): real {
        return head + rail * (0.5 - Math.max(-most, Math.min(most, gain)) / (2 * most));
    }
    function number(value: real): string {
        return Math.abs(value).toLocaleString(Qt.locale("cs_CZ"), "f", value % 1 ? 1 : 0);
    }

    implicitHeight: 208

    Repeater {
        model: [root.most, root.most / 2, 0, -root.most / 2, -root.most]

        Rectangle {
            required property real modelData

            y: Math.round(root.place(modelData))
            width: root.width
            height: 1
            color: Theme.text
            opacity: modelData === 0 ? 0.25 : 0.08
        }
    }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillColor: Qt.alpha(Theme.accent, 0.16)

            PathPolyline {
                path: root.points.length ? [Qt.point(root.points[0].x, root.place(0)), ...root.points, Qt.point(root.points[root.points.length - 1].x, root.place(0))] : []
            }
        }
        ShapePath {
            strokeColor: Qt.alpha(Theme.accent, 0.7)
            strokeWidth: 2
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap

            PathPolyline {
                path: root.points
            }
        }
    }
    Repeater {
        id: sliders

        model: SoundSettings.frequencies

        Item {
            id: band

            required property int index
            required property double modelData
            readonly property double gain: root.gains[index] ?? 0
            readonly property string name: modelData < 1000 ? qsTr("%1 Hz").arg(Math.round(modelData)) : qsTr("%1 kHz").arg(root.number(Math.round(modelData / 100) / 10))

            function put(gain: real) {
                SoundSettings.setGain(index, Math.round(gain * 2) / 2);
            }

            x: index * root.column
            width: root.column
            height: root.height
            Accessible.role: Accessible.Slider
            Accessible.name: name
            Accessible.onIncreaseAction: put(gain + 0.5)
            Accessible.onDecreaseAction: put(gain - 0.5)

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: (band.gain > 0 ? "+" : band.gain < 0 ? "−" : "") + root.number(Math.round(band.gain * 10) / 10)
                color: band.gain === 0 ? Theme.faint : Theme.text
                font.pixelSize: 12
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.head
                width: 4
                height: root.rail
                radius: 2
                color: Theme.text
                opacity: mouse.containsMouse || mouse.pressed ? 0.26 : 0.14
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.place(band.gain) - height / 2
                width: 16
                height: 16
                radius: 8
                color: "white"
                border.width: Theme.dark ? 0 : 1
                border.color: "#22000000"
                scale: mouse.pressed ? 1.2 : 1

                Behavior on scale {
                    NumberAnimation {
                        duration: Theme.quick
                    }
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                text: band.modelData < 1000 ? Math.round(band.modelData) : qsTr("%1k").arg(root.number(Math.round(band.modelData / 100) / 10))
                color: Theme.dim
                font.pixelSize: 12
            }
            MouseArea {
                id: mouse

                function follow(y: real) {
                    band.put(root.most * (1 - 2 * (y - root.head) / root.rail));
                }

                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                preventStealing: true
                onPressed: event => follow(event.y)
                onPositionChanged: event => {
                    if (pressed)
                        follow(event.y);
                }
                onDoubleClicked: band.put(0)
            }
            WheelSteps {
                onStepped: steps => band.put(band.gain + steps * 0.5)
            }
        }
    }
}
