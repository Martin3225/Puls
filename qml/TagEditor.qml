import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Puls

// Editor of the tags inside a file. The file keeps its time, so its place in the list does not change.
Popup {
    id: root

    property string error

    function edit(track: double) {
        error = "";
        form.track = track;
        open();
        title.input.forceActiveFocus();
    }
    function save() {
        error = "";
        form.save({
            "title": title.value,
            "artist": artist.value,
            "album": album.value,
            "albumArtist": albumArtist.value,
            "genre": genre.value,
            "year": year.value,
            "trackNumber": number.value,
            "comment": comment.value,
            "moods": moods.value
        });
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(860, parent.width - 40)
    height: Math.min(content.implicitHeight + 48, parent.height - 40)
    padding: 24
    modal: true
    focus: true
    closePolicy: form.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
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

    TagForm {
        id: form

        onSaved: {
            root.close();
            App.notify(qsTr("Saved"));
        }
        onFailed: message => root.error = message
    }
    FileDialog {
        id: picker

        title: qsTr("Choose a picture")
        nameFilters: [qsTr("Pictures (*.jpg *.jpeg *.png *.webp)")]
        onAccepted: form.chooseCover(selectedFile)
    }

    component Field: ColumnLayout {
        id: field

        property string name
        property string label
        property string value: box.text
        readonly property TextField input: box

        spacing: 4
        Layout.fillWidth: true

        Label {
            text: field.label
            color: Theme.dim
            font.pixelSize: 13
        }
        TextBox {
            id: box

            Layout.fillWidth: true
            text: form.fields[field.name] ?? ""
            onAccepted: root.save()
            Connections {
                target: form
                function onTrackChanged() {
                    box.text = form.fields[field.name] ?? "";
                    box.cursorPosition = 0;
                }
            }
        }
    }

    contentItem: Flickable {
        id: scroll

        contentHeight: content.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: contentHeight > height

        SmoothWheel {
            flick: scroll
        }
        ColumnLayout {
            id: content

            width: parent.width
            spacing: 16

            Column {
                Layout.fillWidth: true

                Label {
                    text: qsTr("Metadata")
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                }
                Label {
                    width: parent.width
                    text: form.fields.file ?? ""
                    color: Theme.dim
                    font.pixelSize: 13
                    elide: Text.ElideMiddle
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: root.width > 640 ? 2 : 1
                columnSpacing: 24
                rowSpacing: 16

                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 280
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 280
                        Layout.preferredHeight: preview.status === Image.Ready && preview.implicitWidth > 0 ? Math.min(280, 280 * preview.implicitHeight / preview.implicitWidth) : 158
                        radius: 12
                        color: preview.status === Image.Ready ? "transparent" : Theme.hover

                        Image {
                            id: preview

                            anchors.fill: parent
                            fillMode: Image.PreserveAspectFit
                            source: form.cover
                        }
                        Icon {
                            anchors.centerIn: parent
                            name: "image"
                            size: 42
                            color: Theme.faint
                            visible: !form.cover
                        }
                        DropArea {
                            anchors.fill: parent
                            onDropped: drop => {
                                drop.accept(Qt.CopyAction);
                                if (drop.hasUrls)
                                    form.chooseCover(drop.urls[0]);
                            }
                        }
                    }
                    Flow {
                        Layout.preferredWidth: 280
                        spacing: 6

                        IconButton {
                            icon: "folder"
                            tip: qsTr("Choose a picture from a file")
                            filled: true
                            onClicked: picker.open()
                        }
                        IconButton {
                            icon: "download"
                            tip: qsTr("Download the thumbnail from YouTube")
                            filled: true
                            enabled: !form.busy
                            onClicked: form.fetchCover(comment.value)
                        }
                        IconButton {
                            icon: "image"
                            tip: qsTr("Paste a picture from the clipboard")
                            filled: true
                            onClicked: form.pasteCover()
                        }
                        IconButton {
                            icon: "trash"
                            tip: qsTr("Remove the cover")
                            filled: true
                            enabled: form.cover
                            onClicked: form.removeCover()
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 12

                    Field {
                        id: title
                        name: "title"
                        label: qsTr("Title")
                    }
                    Field {
                        id: artist
                        name: "artist"
                        label: qsTr("Artist")
                    }
                    RowLayout {
                        spacing: 12

                        Field {
                            id: album
                            name: "album"
                            label: qsTr("Album")
                        }
                        Field {
                            id: albumArtist
                            name: "albumArtist"
                            label: qsTr("Album artist")
                        }
                    }
                    RowLayout {
                        spacing: 12

                        Field {
                            id: genre
                            name: "genre"
                            label: qsTr("Genre")
                        }
                        Field {
                            id: year
                            name: "year"
                            label: qsTr("Year")
                            Layout.maximumWidth: 100
                            input.validator: RegularExpressionValidator {
                                regularExpression: /[0-9]{0,4}/
                            }
                        }
                        Field {
                            id: number
                            name: "trackNumber"
                            label: qsTr("Track")
                            Layout.maximumWidth: 80
                            input.validator: RegularExpressionValidator {
                                regularExpression: /[0-9]{0,4}/
                            }
                        }
                    }
                    Field {
                        id: comment
                        name: "comment"
                        label: qsTr("Comment (link to the video)")
                    }
                    Field {
                        id: moods
                        name: "moods"
                        visible: form.track > 0 // nothing about a guest is remembered
                        label: qsTr("Moods, separated by commas (saved only in Puls)")
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: root.error || qsTr("The date of the file stays the same.")
                    color: root.error ? Theme.danger : Theme.faint
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                PillButton {
                    text: qsTr("Cancel")
                    enabled: !form.busy
                    onClicked: root.close()
                }
                PillButton {
                    text: form.busy ? qsTr("Working…") : qsTr("Save")
                    strong: true
                    enabled: !form.busy
                    onClicked: root.save()
                }
            }
        }
    }
}
