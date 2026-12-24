pragma Singleton

import QtQuick
import Puls

QtObject {
    readonly property bool dark: Settings.colours === 0 ? Application.styleHints.colorScheme !== Qt.ColorScheme.Light
                                                        : Settings.colours === 2

    readonly property color base: dark ? "#121317" : "#f7f8fa"
    readonly property color text: dark ? "#f5f5f7" : "#1a1b1f"
    readonly property color dim: dark ? "#b3f5f5f7" : "#a61a1b1f"
    readonly property color faint: dark ? "#73f5f5f7" : "#731a1b1f"
    readonly property color line: dark ? "#17ffffff" : "#17000000"
    readonly property color card: dark ? "#14ffffff" : "#73ffffff"
    readonly property color hover: dark ? "#1affffff" : "#14000000"
    readonly property color pressed: dark ? "#2bffffff" : "#24000000"
    // Menus, tips and windows keep to the colour of the cover as well.
    readonly property color popup: Qt.hsla(Artwork.accent.hslHue, Math.min(dark ? 0.32 : 0.55, Artwork.accent.hslSaturation * 0.55), dark ? 0.155 : 0.965, 1)
    readonly property color danger: dark ? "#ff8a80" : "#c62828"

    // The colour of the cover, as light or dark as readable text on top of the background needs.
    readonly property color accent: Qt.hsla(Artwork.accent.hslHue, Math.min(0.78, Math.max(0.15, Artwork.accent.hslSaturation)),
                                            dark ? 0.70 : 0.40, 1)
    readonly property color accentInk: dark ? "#101114" : "#ffffff"

    property int corner: 0 // of the window, set by Main.qml; whatever fills the window has to keep to it
    property Item backdrop // the one behind everything, set by Main.qml as well
    readonly property int radius: 12
    readonly property int quick: 130
    readonly property int normal: 240
}
