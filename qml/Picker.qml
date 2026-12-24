import QtQuick
import Puls

// A button that shows the chosen option and opens a menu with the others.
PillButton {
    id: root

    required property var options // [{text, value}]
    property var value
    property bool several: false // `value` is then a list and choosing adds or removes
    property string none: qsTr("Libovolně")

    signal chosen(var value)

    function isChosen(option: var): bool {
        return several ? (value ?? []).includes(option) : value === option;
    }

    text: {
        if (several) {
            const count = (value ?? []).length;
            return count === 0 ? none : count === 1 ? (options.find(option => option.value === value[0])?.text ?? value[0]) : qsTr("%1 vybrané").arg(count);
        }
        return options.find(option => option.value === value)?.text ?? none;
    }
    icon: "down"
    onClicked: menu.popup(root, 0, root.height + 4)

    DropMenu {
        id: menu

        height: Math.min(implicitHeight, 420)

        Repeater {
            model: root.options

            MenuEntry {
                required property var modelData

                text: modelData.text
                iconName: root.isChosen(modelData.value) ? "check" : ""
                onTriggered: {
                    if (!root.several) {
                        root.chosen(modelData.value);
                        return;
                    }
                    const list = Array.from(root.value ?? []);
                    const at = list.indexOf(modelData.value);
                    if (at >= 0)
                        list.splice(at, 1);
                    else
                        list.push(modelData.value);
                    root.chosen(list);
                }
            }
        }
    }
}
