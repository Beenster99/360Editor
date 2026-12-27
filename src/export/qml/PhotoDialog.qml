import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Exports photos, all at once or only the one on screen. `photos` holds the settings and does the work.
Dialog {
    id: root
    signal helpWanted()

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 480
    modal: true
    closePolicy: photos.running ? Popup.NoAutoClose : Popup.CloseOnEscape
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: photos.clearResult()

    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")) }

    Shortcut { sequence: "F1"; onActivated: root.helpWanted() }
    FolderDialog {
        id: chooser
        title: qsTr("Save the photos in")
        onAccepted: photos.folder = selectedFolder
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
            text: photos.finished ? (photos.done < photos.total ? qsTr("Export stopped") : qsTr("Export finished")) : photos.running ? qsTr("Exporting") : qsTr("Export photos")
            color: Theme.text
            font.pixelSize: 18
            font.bold: true
        }

        GridLayout {
            visible: !photos.running && !photos.finished
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: 8
            Label { visible: which.visible; text: qsTr("Photos"); color: Theme.quiet }
            Choice {
                id: which
                property string label: qsTr("Which photos")
                visible: photos.current !== "" && photos.all > 1
                Accessible.name: label
                model: [qsTr("All %1 photos").arg(photos.all), qsTr("Only %1").arg(photos.current)]
                currentIndex: photos.onlyCurrent ? 1 : 0
                onActivated: i => photos.onlyCurrent = i === 1
            }
            Label { text: qsTr("Save"); color: Theme.quiet }
            Choice {
                property string label: qsTr("What to save")
                Accessible.name: label
                model: [qsTr("The view you chose for each"), qsTr("The whole 360 photo, with your colours")]
                currentIndex: photos.sphere ? 1 : 0
                onActivated: i => photos.sphere = i === 1
            }
            Label { visible: !photos.sphere; text: qsTr("Size"); color: Theme.quiet }
            Choice {
                property string label: qsTr("Size of the photos")
                visible: !photos.sphere
                Accessible.name: label
                model: photos.sizes
                currentIndex: photos.size
                onActivated: i => photos.size = i
            }
            Label { text: qsTr("Format"); color: Theme.quiet }
            Choice {
                property string label: qsTr("Format of the photos")
                Accessible.name: label
                model: [qsTr("JPEG: opens everywhere"), qsTr("PNG: no loss, much larger")]
                currentIndex: photos.png ? 1 : 0
                onActivated: i => photos.png = i === 1
            }
            Label { text: qsTr("Save in"); color: Theme.quiet }
            RowLayout {
                Label { text: root.localPath(photos.folder); color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                PushButton { text: qsTr("Change"); onClicked: chooser.open() }
            }
        }
        Label {
            visible: !photos.running && !photos.finished
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: photos.count === 0 ? Theme.warning : Theme.quiet
            text: !photos.ready ? qsTr("Reading the photos…")
                : photos.count === 0 ? qsTr("There is no 360 photo to save whole.")
                : photos.leftOut > 0 ? qsTr("%1 to export. Ordinary photos are left out: %2.").arg(photos.count).arg(photos.leftOut)
                : photos.sphere ? qsTr("The view and effects don't count here. A photo whose colours you didn't change is copied as it is.")
                : qsTr("Your original photos are not changed, and nothing in the folder is replaced.")
        }

        ProgressBar { visible: photos.running; Layout.fillWidth: true; value: photos.total > 0 ? photos.done / photos.total : 0; palette.dark: Theme.accent; palette.midlight: Theme.line }
        Label { visible: photos.running; color: Theme.text; text: qsTr("%1 of %2 done").arg(photos.done).arg(photos.total) }

        Label {
            visible: photos.finished
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.text
            text: photos.written === 1 ? qsTr("1 photo saved in %1").arg(root.localPath(photos.folder)) : qsTr("%1 photos saved in %2").arg(photos.written).arg(root.localPath(photos.folder))
        }
        Label {
            visible: photos.finished && photos.problems.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            text: photos.problems.slice(0, 5).join("\n") + (photos.problems.length > 5 ? "\n" + qsTr("And %1 more").arg(photos.problems.length - 5) : "")
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            PushButton { visible: photos.running; text: qsTr("Stop"); onClicked: photos.cancel() }
            PushButton { visible: photos.finished && photos.written > 0; text: qsTr("Open folder"); onClicked: Qt.openUrlExternally(photos.folder) }
            PushButton { visible: !photos.running; text: photos.finished ? qsTr("Close") : qsTr("Cancel"); onClicked: root.close() }
            PushButton { visible: !photos.running && !photos.finished; text: qsTr("Export"); enabled: photos.ready && photos.count > 0; highlighted: true; onClicked: photos.run() }
        }
    }
}
