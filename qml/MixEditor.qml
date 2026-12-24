import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Puls

// Rules of the user's own mix.
Popup {
    id: root

    property string key
    property var rules: ({})
    property int matching: 0

    function edit(which: string) {
        key = which;
        rules = MixList.rulesOf(which);
        name.text = which ? MixList.nameOf(which) : "";
        matching = MixList.count(rules);
        open();
        name.forceActiveFocus();
    }
    // Sets several rules at once; undefined ones stop mattering.
    function put(changes: var) {
        const next = Object.assign({}, rules, changes);
        for (const rule of Object.keys(next)) {
            if (next[rule] === undefined)
                delete next[rule];
        }
        rules = next;
        matching = MixList.count(rules);
    }
    function list(texts: var): var {
        return texts.map(text => ({
                    text: text,
                    value: text
                }));
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(620, parent.width - 40)
    height: Math.min(form.implicitHeight + 130, parent.height - 40)
    padding: 24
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

    component Rule: RowLayout {
        property alias text: label.text

        Layout.fillWidth: true
        spacing: 12

        Label {
            id: label

            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
    }

    contentItem: ColumnLayout {
        spacing: 14

        Flickable {
            id: scroll

            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: form.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: SlimScroll {}

            SmoothWheel {
                flick: scroll
            }
            ColumnLayout {
                id: form

                width: parent.width - 12
                spacing: 10

                TextBox {
                    id: name

                    Layout.fillWidth: true
                    Layout.bottomMargin: 4
                    placeholderText: qsTr("Název mixu")
                    onAccepted: save.clicked()
                }
                Rule {
                    text: qsTr("Nálada, kterou mají přiřazenou")

                    Picker {
                        several: true
                        options: root.list([qsTr("Klidná"), qsTr("Veselá"), qsTr("Smutná"), qsTr("Energická"), qsTr("Epická"), qsTr("Temná"),
                                qsTr("Nostalgická"), qsTr("Na soustředění"), qsTr("Na cvičení")])
                        value: root.rules.moods ?? []
                        onChosen: value => root.put({
                            moods: value.length ? value : undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("Energie podle zvuku")

                    Picker {
                        options: [
                            {
                                text: qsTr("Libovolná"),
                                value: "0-1"
                            },
                            {
                                text: qsTr("Klidná"),
                                value: "0-0.36"
                            },
                            {
                                text: qsTr("Střední"),
                                value: "0.3-0.66"
                            },
                            {
                                text: qsTr("Vysoká"),
                                value: "0.66-1"
                            }
                        ]
                        value: (root.rules.energyFrom ?? 0) + "-" + (root.rules.energyTo ?? 1)
                        onChosen: value => root.put({
                            energyFrom: Number(value.split("-")[0]),
                            energyTo: Number(value.split("-")[1])
                        })
                    }
                }
                Rule {
                    text: qsTr("Barva zvuku")

                    Picker {
                        options: [
                            {
                                text: qsTr("Libovolná"),
                                value: "0-1"
                            },
                            {
                                text: qsTr("Temná"),
                                value: "0-0.4"
                            },
                            {
                                text: qsTr("Jasná"),
                                value: "0.5-1"
                            }
                        ]
                        value: (root.rules.brightnessFrom ?? 0) + "-" + (root.rules.brightnessTo ?? 1)
                        onChosen: value => root.put({
                            brightnessFrom: Number(value.split("-")[0]),
                            brightnessTo: Number(value.split("-")[1])
                        })
                    }
                }
                Rule {
                    text: qsTr("Ze složek")

                    Picker {
                        several: true
                        none: qsTr("Ze všech")
                        options: root.opened ? root.list(Downloads.folders().filter(folder => folder)) : []
                        value: root.rules.folders ?? []
                        onChosen: value => root.put({
                            folders: value.length ? value : undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("Kolikrát už hrály")

                    Picker {
                        options: [
                            {
                                text: qsTr("Libovolně"),
                                value: "0/-1"
                            },
                            {
                                text: qsTr("Ještě nikdy"),
                                value: "0/0"
                            },
                            {
                                text: qsTr("Nejvýš třikrát"),
                                value: "0/3"
                            },
                            {
                                text: qsTr("Aspoň jednou"),
                                value: "1/-1"
                            },
                            {
                                text: qsTr("Aspoň pětkrát"),
                                value: "5/-1"
                            },
                            {
                                text: qsTr("Aspoň dvacetkrát"),
                                value: "20/-1"
                            }
                        ]
                        value: (root.rules.playsFrom ?? 0) + "/" + (root.rules.playsTo ?? -1)
                        onChosen: value => root.put({
                            playsFrom: Number(value.split("/")[0]),
                            playsTo: Number(value.split("/")[1])
                        })
                    }
                }
                Rule {
                    text: qsTr("Naposledy hrály")

                    Picker {
                        options: [
                            {
                                text: qsTr("Kdykoliv"),
                                value: 0
                            },
                            {
                                text: qsTr("Před víc než týdnem"),
                                value: 7
                            },
                            {
                                text: qsTr("Před víc než měsícem"),
                                value: 30
                            },
                            {
                                text: qsTr("Před víc než půl rokem"),
                                value: 180
                            }
                        ]
                        value: root.rules.unheardDays ?? 0
                        onChosen: value => root.put({
                            unheardDays: value || undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("Přidané do knihovny")

                    Picker {
                        options: [
                            {
                                text: qsTr("Kdykoliv"),
                                value: 0
                            },
                            {
                                text: qsTr("Za poslední týden"),
                                value: 7
                            },
                            {
                                text: qsTr("Za poslední měsíc"),
                                value: 30
                            },
                            {
                                text: qsTr("Za poslední rok"),
                                value: 365
                            }
                        ]
                        value: root.rules.addedWithinDays ?? 0
                        onChosen: value => root.put({
                            addedWithinDays: value || undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("Hodnocení")

                    Picker {
                        options: [
                            {
                                text: qsTr("Libovolné"),
                                value: 0
                            },
                            {
                                text: qsTr("Oblíbené"),
                                value: 9
                            },
                            {
                                text: qsTr("Aspoň 3 hvězdy"),
                                value: 3
                            },
                            {
                                text: qsTr("5 hvězd"),
                                value: 5
                            }
                        ]
                        value: root.rules.liked ? 9 : root.rules.ratingFrom ?? 0
                        onChosen: value => root.put({
                            liked: value === 9 || undefined,
                            ratingFrom: value === 9 || !value ? undefined : value
                        })
                    }
                }
                Rule {
                    text: qsTr("Délka skladby")

                    Picker {
                        options: [
                            {
                                text: qsTr("Libovolná"),
                                value: 0
                            },
                            {
                                text: qsTr("Do 4 minut"),
                                value: 4
                            },
                            {
                                text: qsTr("Do 10 minut"),
                                value: 10
                            }
                        ]
                        value: root.rules.minutesTo ?? 0
                        onChosen: value => root.put({
                            minutesTo: value || undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("Pořadí")

                    Picker {
                        options: [qsTr("Čistá náhoda"), qsTr("Náhoda, oblíbené mají přednost"), qsTr("Od nejhranější"), qsTr("Od nejméně hrané"),
                            qsTr("Od nejnovější"), qsTr("Od nejdéle neslyšené")].map((text, index) => ({
                                    text: text,
                                    value: index
                                }))
                        value: root.rules.order ?? 1
                        onChosen: value => root.put({
                            order: value
                        })
                    }
                }
                Rule {
                    text: qsTr("Nejvíc skladeb")

                    Picker {
                        options: [25, 50, 100, 200, 0].map(count => ({
                                    text: count ? String(count) : qsTr("Všechny"),
                                    value: count
                                }))
                        value: root.rules.limit ?? 100
                        onChosen: value => root.put({
                            limit: value
                        })
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: root.matching > 0 ? qsTr("Odpovídá %1").arg(App.songs(root.matching)) : qsTr("Zatím neodpovídá nic")
                color: Theme.dim
                font.pixelSize: 13
            }
            PillButton {
                text: qsTr("Smazat")
                danger: true
                visible: root.key
                onClicked: {
                    MixList.remove(root.key);
                    root.close();
                }
            }
            PillButton {
                text: qsTr("Zrušit")
                onClicked: root.close()
            }
            PillButton {
                id: save

                text: qsTr("Uložit")
                strong: true
                onClicked: {
                    MixList.save(root.key, name.text, root.rules);
                    root.close();
                }
            }
        }
    }
}
