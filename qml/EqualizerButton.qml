import QtQuick
import Puls

// Opens the equalizer. The middle button turns it on and off, the wheel goes through its profiles.
IconButton {
    id: root

    function turn(steps: int) {
        const profiles = SoundSettings.profiles;
        const at = profiles.findIndex(profile => profile.value === SoundSettings.profile);
        const to = Math.max(0, Math.min(profiles.length - 1, at - steps));
        if (to !== at)
            SoundSettings.choose(profiles[to].value);
    }

    icon: "equalizer"
    checked: Settings.equalizer || SoundSettings.active
    color: checked ? Theme.accent : Theme.text
    tip: !Settings.equalizer ? qsTr("Equalizer and effects (E)") : (SoundSettings.changed ? qsTr("Equalizer: %1, not saved (E)") : qsTr("Equalizer: %1 (E)")).arg(SoundSettings.profileName)

    TapHandler {
        id: middle

        acceptedButtons: Qt.MiddleButton
        onTapped: Settings.equalizer = !Settings.equalizer
    }
    WheelSteps {
        // Pressing a wheel often turns it a little. And another profile would throw away sliders
        // that somebody has moved and not saved.
        enabled: Settings.equalizer && !SoundSettings.changed && !middle.pressed
        onStepped: steps => root.turn(steps)
    }
}
