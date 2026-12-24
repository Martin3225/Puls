import QtQuick
import Puls

// Listening time in days, months or years.
Item {
    id: root

    required property var bars
    property bool grown: true // false draws all bars at zero, so that they can grow
    property int growth: 0
    property bool axis: true
    property color ink: Theme.accent
    property int hovered: -1

    readonly property real most: bars.reduce((sum, bar) => Math.max(sum, bar.seconds), 0)
    readonly property real step: {
        const steps = [60, 300, 600, 900, 1800, 3600, 7200, 10800, 18000, 36000, 72000, 180000, 360000, 720000, 1800000, 3600000];
        return steps.find(value => most / value <= 4) ?? steps[steps.length - 1];
    }
    readonly property int lines: Math.max(1, Math.ceil(most / step))
    readonly property real ceiling: lines * step
    readonly property real inset: axis ? 52 : 0
    readonly property real plotHeight: height - 26
    readonly property real slot: (width - inset) / Math.max(1, bars.length)
    readonly property int busiest: most > 0 ? bars.findIndex(bar => bar.seconds === most) : -1

    function tick(seconds: real): string {
        return seconds >= 3600 ? qsTr("%1 h").arg((seconds / 3600).toLocaleString(Qt.locale("cs_CZ"), "f", 0)) : qsTr("%1 min").arg(seconds / 60);
    }

    implicitHeight: 200
    Accessible.role: Accessible.Chart
    Accessible.name: busiest >= 0 ? qsTr("Nejvíc: %1, %2").arg(bars[busiest].name).arg(App.longTime(most)) : ""

    Repeater {
        model: root.axis ? root.lines + 1 : 1

        Item {
            required property int index
            readonly property real value: index * root.step

            y: Math.round(root.plotHeight * (1 - value / root.ceiling))
            width: root.width

            Rectangle {
                x: root.inset
                width: parent.width - x
                height: 1
                color: Theme.line
            }
            Label {
                anchors.right: parent.left
                anchors.rightMargin: -root.inset + 10
                anchors.verticalCenter: parent.top
                text: root.tick(parent.value)
                color: Theme.faint
                font.pixelSize: 11
                visible: root.axis && parent.index > 0
            }
        }
    }
    Repeater {
        model: root.bars

        Item {
            id: bar

            required property int index
            required property var modelData

            x: root.inset + index * root.slot
            width: root.slot
            height: root.height

            Rectangle {
                id: column

                readonly property real full: root.plotHeight * bar.modelData.seconds / root.ceiling

                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(2, Math.min(24, root.slot * 0.66, root.slot - 2))
                height: root.grown ? (bar.modelData.seconds > 0 ? Math.max(2, full) : 0) : 0
                y: root.plotHeight - height
                topLeftRadius: Math.min(4, height, width / 2)
                topRightRadius: topLeftRadius
                color: root.ink
                opacity: root.hovered < 0 || root.hovered === bar.index ? 1 : 0.55

                Behavior on height {
                    enabled: root.growth > 0
                    SequentialAnimation {
                        PauseAnimation {
                            duration: bar.index * root.growth / Math.max(1, root.bars.length) * 0.6
                        }
                        NumberAnimation {
                            duration: root.growth
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.plotHeight + 7
                text: bar.modelData.label
                color: bar.modelData.future ? Theme.faint : Theme.dim
                font.pixelSize: 11
                elide: Text.ElideNone
            }
            HoverHandler {
                onHoveredChanged: {
                    if (hovered)
                        root.hovered = bar.index;
                    else if (root.hovered === bar.index)
                        root.hovered = -1;
                }
            }
        }
    }
    ChartTip {
        readonly property var bar: root.bars[root.hovered]

        shown: root.hovered >= 0 && bar !== undefined
        value: bar ? (bar.seconds > 0 ? App.longTime(bar.seconds) : qsTr("nic")) : ""
        name: bar?.name ?? ""
        at: Qt.point(root.inset + (root.hovered + 0.5) * root.slot, bar ? root.plotHeight * (1 - bar.seconds / root.ceiling) : 0)
        space: root
    }
}
