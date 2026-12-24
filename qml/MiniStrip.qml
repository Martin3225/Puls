import QtQuick
import Puls

// A small spectrum between the two times. Not drawn at all while nothing plays.
ShaderEffect {
    readonly property real count: Math.floor(width / 6)
    readonly property size size: Qt.size(width, height)
    readonly property color ink: Theme.accent
    readonly property matrix4x4 bands0: Visualizer.bands0
    readonly property matrix4x4 bands1: Visualizer.bands1
    readonly property matrix4x4 bands2: Visualizer.bands2
    readonly property matrix4x4 bands3: Visualizer.bands3

    visible: Visualizer.active
    vertexShader: "qrc:/shaders/quad.vert.qsb"
    fragmentShader: "qrc:/shaders/ministrip.frag.qsb"
}
