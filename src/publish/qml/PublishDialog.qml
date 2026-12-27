import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import E360
import "."

// What goes with the video to YouTube. `publish` holds the details, checks them and makes the folder.
Dialog {
    id: root
    signal helpWanted()
    signal thumbnailWanted()
    signal transcriptWanted()
    signal aiWanted()
    signal chapterWanted(int index)
    signal queueWanted()
    signal uploadWanted()
    function clock(s) { return Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0") }
    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")) }
    function mend(problem) {
        if (problem.fix === "title") title.forceActiveFocus()
        else if (problem.fix === "description") description.forceActiveFocus()
        else if (problem.fix === "tags") tags.forceActiveFocus()
        else if (problem.fix === "thumbnail") root.thumbnailWanted()
        else if (problem.fix === "transcript") { root.close(); root.transcriptWanted() }
        else if (problem.fix === "chapter") { root.close(); root.chapterWanted(problem.at) }
        else if (problem.fix === "join") project.removeChapter(problem.at)
    }
    readonly property var mending: ({ title: qsTr("Change it"), description: qsTr("Change it"), tags: qsTr("Change them"), thumbnail: qsTr("Make one"), transcript: qsTr("Add them"), chapter: qsTr("Show it"), join: qsTr("Remove a chapter") })

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 24, 1080)
    height: Math.min(parent.height - 24, 780)
    modal: true
    closePolicy: Popup.CloseOnEscape
    padding: 16
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: { player.pause(); exporter.matchProject(); exporter.youtube = true; thumbnail.show() }
    onClosed: thumbnail.active = false
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }

    FolderDialog {
        id: folderPicker
        title: qsTr("Choose where to put the folder")
        onAccepted: publish.place = selectedFolder
    }

    component Heading: Label { color: Theme.text; font.bold: true }
    component Box: Rectangle { property Item of; color: Theme.window; radius: 6; border { width: of.activeFocus ? 2 : 1; color: of.activeFocus ? Theme.accent : Theme.line } }
    component Line: TextField {
        id: line
        property string label
        property string kept
        Accessible.name: label
        signal typed(string text)
        color: Theme.text
        background: Box { of: line }
        // Undo and templates change it here too, without moving the cursor while someone types.
        onKeptChanged: if (text !== kept) text = kept
        onTextEdited: typed(text)
        Component.onCompleted: text = kept
        Layout.fillWidth: true
    }
    component Used: RowLayout {
        property string name
        property int used
        property int most
        Heading { text: parent.name; Layout.fillWidth: true }
        Label { text: qsTr("%1 of %2").arg(parent.used.toLocaleString(Qt.locale(), "f", 0)).arg(parent.most.toLocaleString(Qt.locale(), "f", 0)); color: parent.used > parent.most ? Theme.warning : Theme.quiet; font.pixelSize: 12 }
    }
    component Choice: ComboBox {
        property string label
        Accessible.name: label
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
        Layout.preferredHeight: 34
    }

    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Label { text: qsTr("Publish to YouTube"); color: Theme.text; font { pixelSize: 17; bold: true } }
            Label { text: qsTr("Everything that goes with your video, in one place"); color: Theme.quiet; elide: Text.ElideRight; Layout.fillWidth: true; Layout.leftMargin: 8 }
            IconButton { symbol: "undo"; tip: qsTr("Undo"); enabled: project.canUndo; onClicked: project.undo() }
            IconButton { symbol: "redo"; tip: qsTr("Redo"); enabled: project.canRedo; onClicked: project.redo() }
        }
        RowLayout {
            spacing: 20
            Layout.fillWidth: true
            Layout.fillHeight: true

            // The words.
            ColumnLayout {
                spacing: 8
                Layout.fillWidth: true
                Layout.fillHeight: true
                Flow {
                    spacing: 6
                    Layout.fillWidth: true
                    Repeater {
                        model: publish.templates
                        Row {
                            required property string modelData
                            required property int index
                            PushButton { text: modelData; ToolTip { text: qsTr("Fill in the details from this template"); visible: parent.hovered; delay: 500 } onClicked: publish.useTemplate(index) }
                            IconButton { symbol: "clear"; symbolSize: 14; tip: qsTr("Forget the template %1").arg(modelData); onClicked: publish.removeTemplate(index) }
                        }
                    }
                    IconButton { symbol: "add"; text: qsTr("Keep as a template"); tip: qsTr("Start your next videos with these details"); onClicked: { templateName.visible = true; templateName.forceActiveFocus() } }
                    IconButton { symbol: "ai"; text: qsTr("Let AI write these"); tip: qsTr("Titles to choose from, a description, tags and chapters, from your video"); onClicked: { root.close(); root.aiWanted() } }
                }
                TextField {
                    id: templateName
                    visible: false
                    placeholderText: qsTr("Name of the template, then Enter")
                    Accessible.name: placeholderText
                    color: Theme.text
                    background: Box { of: templateName }
                    onAccepted: { publish.saveTemplate(text); clear(); visible = false }
                    Keys.onEscapePressed: { clear(); visible = false }
                    Layout.fillWidth: true
                }
                Used { name: qsTr("Title"); used: publish.titleUsed; most: publish.mostTitle }
                Line { id: title; label: qsTr("Title of the video"); kept: publish.title; onTyped: text => publish.title = text }
                Used { name: qsTr("Description"); used: publish.descriptionUsed; most: publish.mostDescription; Layout.topMargin: 6 }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 70
                    TextArea {
                        id: description
                        readonly property string kept: publish.description
                        Accessible.name: qsTr("Description of the video")
                        placeholderText: qsTr("The first two lines show before people choose to read more")
                        wrapMode: TextArea.Wrap
                        color: Theme.text
                        background: Box { of: description }
                        onKeptChanged: if (text !== kept) text = kept
                        onTextChanged: if (text !== kept) publish.description = text
                        Component.onCompleted: text = kept
                        Keys.onTabPressed: nextItemInFocusChain().forceActiveFocus()
                    }
                }
                Label { visible: project.chapters.length > 0; text: qsTr("Your chapters are added below it. To put them somewhere else, write {chapters} there."); color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                Used { name: qsTr("Tags"); used: publish.tagsUsed; most: publish.mostTags; Layout.topMargin: 6 }
                Line { id: tags; label: qsTr("Tags"); placeholderText: qsTr("motorbike, alps, 360 camera"); kept: publish.tags; onTyped: text => publish.tags = text }
                Heading { text: qsTr("Playlist"); Layout.topMargin: 6 }
                Line { label: qsTr("Playlist"); placeholderText: qsTr("Its name on YouTube, if it belongs in one"); kept: publish.playlist; onTyped: text => publish.playlist = text }
            }

            // What goes with them, and the check.
            ScrollView {
                id: side
                Layout.preferredWidth: 340
                Layout.fillHeight: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: side.availableWidth - 12
                    spacing: 8
                    Heading { text: qsTr("Before you publish") }
                    RowLayout {
                        visible: publish.problems.length === 0
                        spacing: 8
                        Icon { name: "tick"; color: Theme.follow }
                        Label { text: qsTr("Everything is ready."); color: Theme.text; Layout.fillWidth: true }
                    }
                    Repeater {
                        model: publish.problems
                        Rectangle {
                            id: card
                            required property var modelData
                            color: Theme.window
                            radius: 6
                            implicitHeight: inside.implicitHeight + 16
                            Layout.fillWidth: true
                            Rectangle { width: 3; height: parent.height; radius: 1.5; color: card.modelData.stops ? Theme.playhead : Theme.warning }
                            RowLayout {
                                id: inside
                                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 12; rightMargin: 8 }
                                spacing: 8
                                Label { text: card.modelData.text; color: Theme.text; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                                PushButton { visible: card.modelData.fix !== ""; text: root.mending[card.modelData.fix] ?? ""; onClicked: root.mend(card.modelData) }
                            }
                        }
                    }

                    Heading { text: qsTr("Thumbnail"); Layout.topMargin: 10 }
                    Rectangle {
                        visible: publish.hasThumbnail
                        color: "black"
                        Layout.fillWidth: true
                        Layout.preferredHeight: width * 9 / 16
                        PictureItem { anchors.fill: parent; picture: thumbnail.picture }
                    }
                    PushButton { text: publish.hasThumbnail ? qsTr("Change the thumbnail") : qsTr("Make a thumbnail"); enabled: exporter.ready; onClicked: root.thumbnailWanted(); Layout.fillWidth: true }

                    Heading { text: qsTr("Chapters"); Layout.topMargin: 10 }
                    Label {
                        visible: project.chapters.length === 0
                        text: qsTr("None yet. Close this, go to where a part of your video begins, and choose Add a chapter in the Edit menu.")
                        color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true
                    }
                    Repeater {
                        model: project.chapters.length
                        RowLayout {
                            id: row
                            required property int index
                            readonly property var part: project.chapters[index] ?? ({ start: 0, name: "" })
                            spacing: 6
                            Label { text: root.clock(row.part.start); color: Theme.quiet; font { pixelSize: 12; features: { "tnum": 1 } } Layout.preferredWidth: 40 }
                            Line { label: qsTr("Name of chapter %1").arg(row.index + 1); placeholderText: qsTr("No name yet"); kept: row.part.name; onTyped: text => project.setChapter(row.index, { name: text }) }
                            IconButton { symbol: "clear"; symbolSize: 14; tip: qsTr("Remove chapter %1").arg(row.index + 1); onClicked: project.removeChapter(row.index) }
                        }
                    }
                    Heading { text: qsTr("Captions"); Layout.topMargin: 10 }
                    Label { text: publish.hasCaptions ? qsTr("Your captions go along as a file, so people can turn them on.") : qsTr("None"); color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                }
            }
        }

        Rectangle { implicitHeight: 1; color: Theme.line; Layout.fillWidth: true }
        RowLayout {
            spacing: 8
            Choice { label: qsTr("Size"); model: exporter.sizes; currentIndex: exporter.size; onActivated: i => exporter.size = i; Layout.preferredWidth: 170 }
            Choice { label: qsTr("Frame rate"); model: exporter.rates; currentIndex: exporter.rate; onActivated: i => exporter.rate = i; Layout.preferredWidth: 180 }
            Label { text: root.localPath(publish.place); color: Theme.quiet; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
            PushButton { text: qsTr("Change"); onClicked: { folderPicker.currentFolder = publish.place; folderPicker.open() } }
            PushButton { text: qsTr("Close"); onClicked: root.close() }
            PushButton {
                text: qsTr("Make the folder")
                enabled: publish.ready && exporter.ready
                ToolTip { text: qsTr("Exports the video, and puts it in a new folder with the thumbnail, the captions and the details"); visible: parent.hovered; delay: 500 }
                onClicked: { publish.makeFolder(); root.close(); root.queueWanted() }
            }
            PushButton {
                text: qsTr("Upload…")
                highlighted: true
                enabled: publish.ready && exporter.ready
                ToolTip { text: qsTr("Makes the folder, and sends everything in it to your YouTube channel"); visible: parent.hovered; delay: 500 }
                onClicked: root.uploadWanted()
            }
        }
    }
}
