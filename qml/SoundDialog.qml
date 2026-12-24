import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Puls

// The equalizer and the effects.
Popup {
    id: root

    property real correction: 0 // of the loudness, in decibels

    function decibels(value: real): string {
        const rounded = Math.round(value * 10) / 10;
        return (rounded < 0 ? "−" : "+") + Math.abs(rounded).toLocaleString(Qt.locale(), "f", 1);
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 24)
    height: Math.min(form.implicitHeight + 2 * padding, parent.height - 24)
    padding: 22
    modal: true
    focus: true
    background: Rectangle {
        color: Theme.popup
        radius: 20
        border.color: Theme.line
    }
    Overlay.modal: Rectangle {
        radius: Theme.corner
        color: "#80000000"
    }
    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: 140
        }
    }
    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: 110
        }
    }

    Timer {
        interval: 500
        repeat: true
        running: root.opened && App.visible
        triggeredOnStart: true
        onTriggered: root.correction = SoundSettings.correction()
    }

    contentItem: Flickable {
        id: scroll

        contentHeight: form.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        clip: true
        ScrollBar.vertical: SlimScroll {}

        SmoothWheel {
            flick: scroll
        }
        ColumnLayout {
            id: form

            width: parent.width - (scroll.contentHeight > scroll.height ? 12 : 0) // beside the scroll bar
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Equalizer")
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                Toggle {
                    name: qsTr("Equalizer")
                    checked: Settings.equalizer
                    onToggled: checked => Settings.equalizer = checked
                }
                IconButton {
                    icon: "close"
                    size: 32
                    iconSize: 16
                    Accessible.name: qsTr("Close the equalizer")
                    onClicked: root.close()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 12
                enabled: Settings.equalizer
                opacity: enabled ? 1 : 0.4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Picker {
                        options: SoundSettings.profiles
                        value: SoundSettings.profile
                        onChosen: value => SoundSettings.choose(value)
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        text: SoundSettings.active && Math.abs(root.correction) >= 0.05 ? qsTr("Loudness evened out by %1 dB").arg(root.decibels(root.correction)) : qsTr("Loudness unchanged")
                        color: Theme.dim
                        font.pixelSize: 13
                    }
                }
                BandSliders {
                    Layout.fillWidth: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: SoundSettings.own ? qsTr("Own profile") : qsTr("Move the sliders and save a profile of your own. A double click resets a slider.")
                        color: Theme.dim
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                        visible: !SoundSettings.changed
                    }
                    PillButton {
                        text: qsTr("Delete the profile")
                        danger: true
                        visible: SoundSettings.own && !SoundSettings.changed
                        onClicked: removal.open()
                    }
                    TextBox {
                        id: name

                        Layout.fillWidth: true
                        placeholderText: qsTr("Name of the profile")
                        visible: SoundSettings.changed
                        onVisibleChanged: text = SoundSettings.own ? SoundSettings.profileName : ""
                        onAccepted: SoundSettings.save(text)
                    }
                    PillButton {
                        text: qsTr("Save the profile")
                        strong: true
                        enabled: name.text.trim()
                        visible: SoundSettings.changed
                        onClicked: SoundSettings.save(name.text)
                    }
                    PillButton {
                        text: qsTr("Revert")
                        visible: SoundSettings.changed
                        onClicked: SoundSettings.revert()
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.line
            }
            Label {
                text: qsTr("Effects")
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                SettingRow {
                    title: qsTr("Stereo width")
                    note: Settings.stereoWidth === 1 ? qsTr("As the song was recorded") : Settings.stereoWidth === 0 ? qsTr("Mono") : qsTr("%1%").arg(Math.round(Settings.stereoWidth * 100))

                    SeekBar {
                        width: 160
                        anchors.verticalCenter: parent.verticalCenter
                        value: Settings.stereoWidth
                        to: 2
                        wheelStep: 0.1
                        onPreviewChanged: {
                            if (dragging)
                                Settings.stereoWidth = Math.round(preview * 10) / 10;
                        }
                        onStepped: delta => Settings.stereoWidth = Math.max(0, Math.min(2, Math.round((Settings.stereoWidth + delta) * 10) / 10))
                    }
                }
                SettingRow {
                    title: qsTr("Room")
                    note: Settings.room > 0 ? qsTr("Room reverberation %1%").arg(Math.round(Settings.room * 100)) : qsTr("No reverberation")

                    SeekBar {
                        width: 160
                        anchors.verticalCenter: parent.verticalCenter
                        value: Settings.room
                        wheelStep: 0.05
                        onPreviewChanged: {
                            if (dragging)
                                Settings.room = Math.round(preview * 20) / 20;
                        }
                        onStepped: delta => Settings.room = Math.max(0, Math.min(1, Math.round((Settings.room + delta) * 20) / 20))
                    }
                }
                SettingRow {
                    title: qsTr("Headphones like speakers")
                    note: qsTr("Each ear hears a little of the other side, so long listening tires less")

                    Toggle {
                        name: qsTr("Headphones like speakers")
                        anchors.verticalCenter: parent.verticalCenter
                        checked: Settings.headphones
                        onToggled: checked => Settings.headphones = checked
                    }
                }
                SettingRow {
                    title: qsTr("Night listening")
                    note: qsTr("Quiet passages get louder and loud ones quieter")

                    Toggle {
                        name: qsTr("Night listening")
                        anchors.verticalCenter: parent.verticalCenter
                        checked: Settings.night
                        onToggled: checked => Settings.night = checked
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: removal

        title: qsTr("Delete the profile?")
        text: qsTr("The profile “%1” will be deleted for good.").arg(SoundSettings.profileName)
        action: qsTr("Delete")
        onAccepted: SoundSettings.remove(SoundSettings.profile)
    }
}
