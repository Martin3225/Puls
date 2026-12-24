import QtQuick
import Puls

// A strip of the background once more, laid over what scrolls beneath it. It fades out at its lower edge.
ShaderEffect {
    id: root

    property real startsAt: 0 // y of the strip in the window; it is as wide as the library pane, which begins on the left
    property real soft: 12 // height of the edge
    readonly property Backdrop behind: Theme.backdrop as Backdrop
    readonly property Image first: behind?.first ?? null
    readonly property Image second: behind?.second ?? null
    readonly property real blend: behind?.blend ?? 0
    readonly property real pulse: behind?.pulse ?? 0
    readonly property real darkness: behind?.darkness ?? 1
    readonly property real dim: 0
    readonly property color base: Theme.base
    readonly property size size: behind ? Qt.size(behind.width, behind.height) : Qt.size(1, 1)
    readonly property real radius: behind?.radius ?? 0
    readonly property vector4d part: Qt.vector4d(0, startsAt / size.height, width / size.width, height / size.height)
    readonly property real fade: soft / Math.max(1, height)

    visible: behind && height > 0
    vertexShader: "qrc:/shaders/quad.vert.qsb"
    fragmentShader: "qrc:/shaders/backdrop.frag.qsb"
}
