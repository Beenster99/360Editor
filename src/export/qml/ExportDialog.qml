import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Choosing what to export. `exporter` holds the choices and makes the files, which ExportQueue shows.
Dialog {
    id: root
    signal helpWanted()
    signal queueWanted()
    property bool forEditor: false  // how it opens
    function openForEditor() { forEditor = true; open() }
    property url file
    // Worked out again whenever a choice or the queue changes.
    readonly property var files: { exporter.handoff; exporter.youtube; exporter.shapes; exporter.size; exporter.rate; exporter.format; exporter.queue; return visible ? exporter.filesFor(file) : [] }
    readonly property real room: visible ? exporter.freeMegabytes(file) : -1

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 560
    modal: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: { exporter.startAfresh(); if (forEditor) exporter.handoff = true; forEditor = false; file = exporter.suggestedFile() }

    function fixEnding() { file = file.toString().replace(/\.(mp4|mov)$/i, "") + exporter.suffix }
    function sizeText(mb) { return mb >= 1000 ? (mb / 1000).toFixed(1) + " GB" : Math.max(1, Math.round(mb)) + " MB" }
    function lengthText(s) { return Math.floor(s / 60) + ":" + (s % 60).toFixed(1).padStart(4, "0") }
    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")) }
    function folderOf(url) { return localPath(url).replace(/[\/\\][^\/\\]*$/, "") }

    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }
    FileDialog {
        id: saver
        title: qsTr("Save the export as")
        fileMode: FileDialog.SaveFile
        defaultSuffix: exporter.suffix.slice(1)
        nameFilters: [exporter.suffix === ".mov" ? qsTr("QuickTime video (*.mov)") : qsTr("MP4 video (*.mp4)")]
        onAccepted: root.file = selectedFile
    }

    FolderDialog {
        id: folderPicker
        title: qsTr("Choose where to put the folder")
        onAccepted: root.file = selectedFolder.toString().replace(/\/$/, "") + "/" + root.file.toString().split("/").pop()
    }

    component Name: Label { color: Theme.quiet; Layout.alignment: Qt.AlignTop; Layout.topMargin: 7 }
    component Choice: ComboBox {
        Layout.fillWidth: true
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
    }
    component Shape: Tick {
        required property string shape
        checked: exporter.shapes.includes(shape)
        onToggled: { exporter.setShape(shape, checked); checked = Qt.binding(() => exporter.shapes.includes(shape)) }
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        RowLayout {
            spacing: 8
            Label { text: qsTr("Export video"); color: Theme.text; font { pixelSize: 18; bold: true } Layout.fillWidth: true }
            PushButton { text: qsTr("Finished video"); highlighted: !exporter.handoff && !exporter.youtube; onClicked: { exporter.handoff = false; exporter.chooseYoutube(false); root.fixEnding() } }
            PushButton { text: qsTr("For YouTube"); highlighted: exporter.youtube; onClicked: { exporter.chooseYoutube(true); root.fixEnding() } }
            PushButton { text: qsTr("For another editor"); highlighted: exporter.handoff; onClicked: { exporter.handoff = true; root.fixEnding() } }
        }
        Label {
            visible: exporter.handoff
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.quiet
            text: qsTr("Makes a folder with a video of each section, your titles and music, and a timeline that DaVinci Resolve and Premiere Pro can import.")
        }
        Label {
            visible: exporter.youtube
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.quiet
            text: qsTr("Uses the settings that YouTube asks for: wide, H.264, %1 megabits a second. Keep 4K if you can, because YouTube shows it sharper on small screens too.").arg(Math.round(exporter.megabits))
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: 8
            Name { visible: !exporter.handoff && !exporter.youtube; text: qsTr("Shapes") }
            GridLayout {
                visible: !exporter.handoff && !exporter.youtube
                columns: 2
                rowSpacing: 0
                Layout.fillWidth: true
                Shape { shape: "16:9"; text: qsTr("16:9 wide") }
                Shape { shape: "9:16"; text: qsTr("9:16 phone") }
                Shape { shape: "1:1"; text: qsTr("1:1 square") }
                Shape { shape: "360"; text: qsTr("360 video"); enabled: exporter.canSphere }
            }
            Name { text: qsTr("Size") }
            Choice { Accessible.name: qsTr("Size"); model: exporter.sizes; currentIndex: exporter.size; onActivated: i => exporter.size = i }
            Name { visible: !exporter.youtube; text: qsTr("Format") }
            Choice {
                visible: !exporter.youtube
                Accessible.name: qsTr("Format")
                model: exporter.formats
                currentIndex: exporter.format
                // The file keeps its name and place, but each format has its own ending.
                onActivated: i => { exporter.format = i; root.fixEnding() }
            }
            Name { visible: exporter.hasQuality; text: qsTr("Quality") }
            Choice {
                visible: exporter.hasQuality
                Accessible.name: qsTr("Quality")
                model: [qsTr("Smaller file"), qsTr("Standard"), qsTr("Best, for more editing")]
                currentIndex: exporter.quality
                onActivated: i => exporter.quality = i
            }
            Name { text: qsTr("Frame rate") }
            Choice { Accessible.name: qsTr("Frame rate"); model: exporter.rates; currentIndex: exporter.rate; onActivated: i => exporter.rate = i }
            Name { visible: !exporter.youtube; text: qsTr("Sound") }
            Tick { visible: !exporter.youtube; text: qsTr("Include the sound"); checked: exporter.sound; onToggled: exporter.sound = checked }
            Name { text: qsTr("Save to") }
            RowLayout {
                Label { text: root.folderOf(root.file); color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                PushButton { text: qsTr("Change"); onClicked: { if (exporter.handoff) folderPicker.open(); else { saver.selectedFile = root.file; saver.open() } } }
            }
        }
        // What will be made, by name.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: made.implicitHeight + 16
            radius: 6
            color: Theme.window
            ColumnLayout {
                id: made
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                spacing: 4
                Repeater {
                    model: root.files
                    RowLayout {
                        required property var modelData
                        spacing: 12
                        Label { text: parent.modelData.name; color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                        Label { text: parent.modelData.detail; color: Theme.quiet; font.pixelSize: 12 }
                    }
                }
            }
        }
        Label {
            readonly property bool tight: root.room >= 0 && root.room < exporter.megabytes * 1.1
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: tight || exporter.missing ? Theme.warning : Theme.quiet
            text: exporter.missing ? qsTr("“%1” can't be opened. Choose Find this clip on its card in the media base, or take it off the timeline.").arg(exporter.missing)
                : !exporter.ready ? qsTr("Reading the clip's motion data…")
                : tight ? qsTr("%1 of video needs about %2, but this disk has only %3 free.").arg(root.lengthText(exporter.seconds)).arg(root.sizeText(exporter.megabytes)).arg(root.sizeText(root.room))
                : qsTr("%1 of video, about %2").arg(root.lengthText(exporter.seconds)).arg(root.sizeText(exporter.megabytes))
        }
        Label {
            visible: exporter.emptyAt >= 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            text: qsTr("There is empty space on the timeline, at %1. The video is black and silent there, and clips after it are part of the video too.").arg(root.lengthText(exporter.emptyAt))
        }
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PushButton { text: qsTr("Cancel"); onClicked: root.close() }
            PushButton {
                text: qsTr("Add to queue")
                enabled: exporter.ready
                ToolTip { text: exporter.running ? qsTr("It is made after the others") : qsTr("It waits there until you start the queue"); visible: parent.hovered; delay: 500 }
                onClicked: { exporter.add(root.file); root.close(); root.queueWanted() }
            }
            PushButton { visible: !exporter.running; text: exporter.waiting > 0 ? qsTr("Export all") : qsTr("Export"); enabled: exporter.ready; highlighted: true; onClicked: { exporter.run(root.file); root.close(); root.queueWanted() } }
        }
    }
}
