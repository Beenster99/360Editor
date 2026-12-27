import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Three states: choosing, exporting, finished. `exporter` holds the settings and does the work.
Dialog {
    id: root
    signal helpWanted()
    property url file
    readonly property bool done: exporter.result.toString() !== ""
    readonly property real room: exporter.freeMegabytes(file)

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 480
    modal: true
    closePolicy: exporter.running ? Popup.NoAutoClose : Popup.CloseOnEscape
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: { if (!exporter.running) { exporter.clearResult(); exporter.matchProject(); file = exporter.suggestedFile() } }

    function sizeText(mb) { return mb >= 1000 ? (mb / 1000).toFixed(1) + " GB" : Math.max(1, Math.round(mb)) + " MB" }
    function lengthText(s) { return Math.floor(s / 60) + ":" + (s % 60).toFixed(1).padStart(4, "0") }
    function leftText(s) {
        if (s < 0) return qsTr("Working out how long this will take…")
        if (s < 60) return qsTr("Less than a minute left")
        return s < 5400 ? qsTr("About %1 min left").arg(Math.round(s / 60)) : qsTr("About %1 hours left").arg((s / 3600).toFixed(1))
    }
    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")) }

    // Also asked when the window is closed, which would throw the export away.
    function askToStop() { stopQuestion.open() }

    Shortcut { sequence: "F1"; onActivated: root.helpWanted() }
    FileDialog {
        id: saver
        title: qsTr("Save the export as")
        fileMode: FileDialog.SaveFile
        defaultSuffix: exporter.suffix.slice(1)
        nameFilters: [exporter.suffix === ".mov" ? qsTr("QuickTime video (*.mov)") : qsTr("MP4 video (*.mp4)")]
        onAccepted: root.file = selectedFile
    }
    Dialog {
        id: stopQuestion
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        padding: 20
        background: Rectangle { color: Theme.raised; border.color: Theme.line; radius: 6 }
        contentItem: ColumnLayout {
            spacing: Theme.gap
            Label { text: qsTr("Stop the export? The unfinished file will be deleted."); color: Theme.text }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                PushButton { text: qsTr("Keep exporting"); onClicked: stopQuestion.close() }
                PushButton { text: qsTr("Stop"); onClicked: { exporter.cancel(); stopQuestion.close() } }
            }
        }
    }
    Connections {
        target: exporter
        function onRunningChanged() { if (!exporter.running) stopQuestion.close() }
    }

    component Choice: ComboBox {
        Layout.fillWidth: true
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
    }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        Label {
            text: root.done ? qsTr("Export finished") : exporter.running ? qsTr("Exporting") : qsTr("Export video")
            color: Theme.text
            font.pixelSize: 18
            font.bold: true
        }

        GridLayout {
            visible: !exporter.running && !root.done
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: 8
            Label { text: qsTr("Size"); color: Theme.quiet }
            Choice { Accessible.name: qsTr("Size"); model: exporter.sizes; currentIndex: exporter.size; onActivated: i => exporter.size = i }
            Label { text: qsTr("Format"); color: Theme.quiet }
            Choice {
                Accessible.name: qsTr("Format")
                model: exporter.formats
                currentIndex: exporter.format
                // The file keeps its name and place, but each format has its own ending.
                onActivated: i => { exporter.format = i; root.file = root.file.toString().replace(/\.(mp4|mov)$/i, "") + exporter.suffix }
            }
            Label { visible: exporter.hasQuality; text: qsTr("Quality"); color: Theme.quiet }
            Choice {
                visible: exporter.hasQuality
                Accessible.name: qsTr("Quality")
                model: [qsTr("Smaller file"), qsTr("Standard"), qsTr("Best, for more editing")]
                currentIndex: exporter.quality
                onActivated: i => exporter.quality = i
            }
            Label { text: qsTr("Frame rate"); color: Theme.quiet }
            Choice { Accessible.name: qsTr("Frame rate"); model: exporter.rates; currentIndex: exporter.rate; onActivated: i => exporter.rate = i }
            Label { text: qsTr("Sound"); color: Theme.quiet }
            Tick { text: qsTr("Include the clip's sound"); checked: exporter.sound; onToggled: exporter.sound = checked }
            Label { text: qsTr("Save to"); color: Theme.quiet }
            RowLayout {
                Label { text: root.localPath(root.file); color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                PushButton { text: qsTr("Change"); onClicked: { saver.selectedFile = root.file; saver.open() } }
            }
        }
        Label {
            readonly property bool tight: root.room >= 0 && root.room < exporter.megabytes * 1.1
            visible: !exporter.running && !root.done
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: tight ? Theme.warning : Theme.quiet
            text: !exporter.ready ? qsTr("Reading the clip's motion data…")
                : tight ? qsTr("%1 of video needs about %2, but this disk has only %3 free.").arg(root.lengthText(exporter.seconds)).arg(root.sizeText(exporter.megabytes)).arg(root.sizeText(root.room))
                : qsTr("%1 of video, about %2").arg(root.lengthText(exporter.seconds)).arg(root.sizeText(exporter.megabytes))
        }

        ProgressBar { visible: exporter.running; Layout.fillWidth: true; value: exporter.progress; palette.dark: Theme.accent; palette.midlight: Theme.line }
        Label {
            visible: exporter.running
            color: Theme.text
            text: Math.floor(exporter.progress * 100) + "% · " + root.leftText(exporter.secondsLeft)
        }
        Label { visible: exporter.running && exporter.encoder; color: Theme.quiet; text: qsTr("Encoding with: %1").arg(exporter.encoder) }

        Label { visible: root.done; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.text; text: root.localPath(exporter.result) }
        Label {
            visible: text !== "" && !exporter.running
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            text: exporter.error || exporter.warning
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            PushButton { visible: exporter.running; text: qsTr("Stop"); onClicked: root.askToStop() }
            PushButton {
                visible: root.done
                text: qsTr("Open folder")
                onClicked: Qt.openUrlExternally(exporter.result.toString().replace(/\/[^\/]*$/, ""))
            }
            PushButton { visible: !exporter.running; text: root.done ? qsTr("Close") : qsTr("Cancel"); onClicked: root.close() }
            PushButton { visible: !exporter.running && !root.done; text: qsTr("Export"); enabled: exporter.ready; opacity: enabled ? 1 : 0.4; highlighted: true; palette.dark: Theme.accent; onClicked: exporter.run(root.file) }
        }
    }
}
