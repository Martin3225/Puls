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
                    placeholderText: qsTr("Name of the mix")
                    onAccepted: save.clicked()
                }
                Rule {
                    text: qsTr("Mood they are marked with")

                    Picker {
                        several: true
                        options: App.moods()
                        value: root.rules.moods ?? []
                        onChosen: value => root.put({
                            moods: value.length ? value : undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("Energy of the sound")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any"),
                                value: "0-1"
                            },
                            {
                                text: qsTr("Calm"),
                                value: "0-0.36"
                            },
                            {
                                text: qsTr("Medium"),
                                value: "0.3-0.66"
                            },
                            {
                                text: qsTr("High"),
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
                    text: qsTr("Tone of the sound")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any"),
                                value: "0-1"
                            },
                            {
                                text: qsTr("Dark"),
                                value: "0-0.4"
                            },
                            {
                                text: qsTr("Bright"),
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
                    text: qsTr("From folders")

                    Picker {
                        several: true
                        none: qsTr("All of them")
                        options: root.opened ? root.list(Downloads.folders().filter(folder => folder)) : []
                        value: root.rules.folders ?? []
                        onChosen: value => root.put({
                            folders: value.length ? value : undefined
                        })
                    }
                }
                Rule {
                    text: qsTr("How many times they were played")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any number"),
                                value: "0/-1"
                            },
                            {
                                text: qsTr("Never yet"),
                                value: "0/0"
                            },
                            {
                                text: qsTr("Three times at most"),
                                value: "0/3"
                            },
                            {
                                text: qsTr("At least once"),
                                value: "1/-1"
                            },
                            {
                                text: qsTr("At least five times"),
                                value: "5/-1"
                            },
                            {
                                text: qsTr("At least twenty times"),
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
                    text: qsTr("Last played")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any time"),
                                value: 0
                            },
                            {
                                text: qsTr("More than a week ago"),
                                value: 7
                            },
                            {
                                text: qsTr("More than a month ago"),
                                value: 30
                            },
                            {
                                text: qsTr("More than half a year ago"),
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
                    text: qsTr("Added to the library")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any time"),
                                value: 0
                            },
                            {
                                text: qsTr("In the last week"),
                                value: 7
                            },
                            {
                                text: qsTr("In the last month"),
                                value: 30
                            },
                            {
                                text: qsTr("In the last year"),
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
                    text: qsTr("Rating")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any rating"),
                                value: 0
                            },
                            {
                                text: qsTr("Favourites"),
                                value: 9
                            },
                            {
                                text: qsTr("At least 3 stars"),
                                value: 3
                            },
                            {
                                text: qsTr("5 stars"),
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
                    text: qsTr("Length of the song")

                    Picker {
                        options: [
                            {
                                text: qsTr("Any"),
                                value: 0
                            },
                            {
                                text: qsTr("Up to 4 minutes"),
                                value: 4
                            },
                            {
                                text: qsTr("Up to 10 minutes"),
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
                    text: qsTr("Order")

                    Picker {
                        options: [qsTr("Completely random"), qsTr("Random, favourites first"), qsTr("Most played first"), qsTr("Least played first"),
                            qsTr("Newest first"), qsTr("Longest unheard first")].map((text, index) => ({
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
                    text: qsTr("Most songs")

                    Picker {
                        options: [25, 50, 100, 200, 0].map(count => ({
                                    text: count ? String(count) : qsTr("All"),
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
                text: root.matching > 0 ? qsTr("Matches %1").arg(App.songs(root.matching)) : qsTr("Nothing matches yet")
                color: Theme.dim
                font.pixelSize: 13
            }
            PillButton {
                text: qsTr("Delete")
                danger: true
                visible: root.key
                onClicked: {
                    MixList.remove(root.key);
                    root.close();
                }
            }
            PillButton {
                text: qsTr("Cancel")
                onClicked: root.close()
            }
            PillButton {
                id: save

                text: qsTr("Save")
                strong: true
                onClicked: {
                    MixList.save(root.key, name.text, root.rules);
                    root.close();
                }
            }
        }
    }
}
