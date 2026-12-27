import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Smaller versions of large clips, which play and scrub easily. They belong to the whole project, not to one clip.
ColumnLayout {
    id: root
    spacing: 8
    readonly property int missing: light.large - light.ready
    property bool sure: false
    function sizeText(mb) { return mb >= 1000 ? qsTr("%1 GB").arg((mb / 1000).toFixed(1)) : qsTr("%1 MB").arg(Math.max(1, Math.round(mb))) }
    function timeText(s) { return s < 0 ? "" : s < 90 ? qsTr("about %1 seconds left").arg(Math.max(1, Math.round(s))) : qsTr("about %1 minutes left").arg(Math.round(s / 60)) }
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }

    Label { text: qsTr("Light copies"); color: Theme.text; font.bold: true }
    Quiet { visible: light.large > 0; text: qsTr("Smaller copies of large clips, for smooth playing and scrubbing. Exports always use the originals.") }
    Quiet { visible: light.large === 0; text: qsTr("The clips of this project are small enough without them.") }

    Quiet { visible: light.making; text: light.left > 1 ? qsTr("Copying %1, then %2 more").arg(light.clip).arg(light.left - 1) : qsTr("Copying %1").arg(light.clip) }
    ProgressBar { visible: light.making; Layout.fillWidth: true; value: light.progress; palette.dark: Theme.accent; Accessible.name: qsTr("Progress of the light copy") }
    Quiet {
        visible: light.making
        text: light.waiting ? qsTr("Waits until playing, tracking and exporting are done") : Math.floor(light.progress * 100) + "%" + (light.secondsLeft >= 0 ? " · " + root.timeText(light.secondsLeft) : "")
    }
    PushButton { visible: light.making; text: qsTr("Stop copying"); onClicked: light.stop(); Layout.fillWidth: true }
    PushButton {
        visible: !light.making && root.missing > 0
        enabled: !light.deleting
        text: root.missing === 1 ? qsTr("Make a light copy") : qsTr("Make %1 light copies").arg(root.missing)
        onClicked: light.make()
        Layout.fillWidth: true
    }
    Quiet { visible: !light.making && root.missing > 0; text: qsTr("Takes about %1 of disk space. You can go on editing.").arg(root.sizeText(light.megabytesToMake)) }
    Label { visible: light.error !== ""; text: light.error; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }

    Tick {
        visible: light.ready > 0
        text: qsTr("Play from light copies")
        checked: light.use
        onToggled: light.use = checked
    }
    Tick {
        text: qsTr("Make them for every large clip")
        checked: light.automatic
        onToggled: light.automatic = checked
    }
    Quiet { visible: light.large > 0 || light.megabytes > 0; text: (light.megabytes > 0 ? qsTr("All light copies: %1").arg(root.sizeText(light.megabytes)) + "\n" : "") + qsTr("New ones go to %1").arg(light.folder); wrapMode: Text.WrapAnywhere }
    RowLayout {
        visible: !root.sure && (light.large > 0 || light.megabytes > 0)
        Layout.fillWidth: true
        PushButton { text: qsTr("Folder…"); onClicked: chooser.open(); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        PushButton { text: qsTr("Delete all…"); visible: light.megabytes > 0; enabled: !light.deleting; onClicked: root.sure = true; Layout.fillWidth: true; Layout.preferredWidth: 1 }
    }
    Quiet { visible: root.sure; text: qsTr("This deletes the light copies of all your projects. Your clips stay as they are, and you can make new copies.") }
    RowLayout {
        visible: root.sure
        Layout.fillWidth: true
        PushButton { text: qsTr("Keep them"); onClicked: root.sure = false; Layout.fillWidth: true; Layout.preferredWidth: 1 }
        PushButton { text: qsTr("Delete copies"); highlighted: true; onClicked: { root.sure = false; light.deleteAll() } Layout.fillWidth: true; Layout.preferredWidth: 1 }
    }
    FolderDialog { id: chooser; title: qsTr("Where should new light copies go?"); onAccepted: light.setFolder(selectedFolder) }
}
