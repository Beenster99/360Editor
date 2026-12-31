import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

ColumnLayout {
    id: root
    spacing: 8
    readonly property bool mine: tracker.person === 0  // otherwise it is for someone in voice tracking
    readonly property bool busy: tracker.running || tracker.picking
    readonly property bool running: mine && tracker.running
    readonly property bool picking: mine && tracker.picking
    Label { text: qsTr("Track a subject"); color: Theme.text; font.bold: true }
    Label {
        Layout.fillWidth: true
        visible: text
        wrapMode: Text.Wrap
        color: tracker.failed && root.mine ? Theme.warning : Theme.quiet
        text: root.picking ? qsTr("Click the subject in the picture, or drag a box round it.")
            : root.running && tracker.progress <= 0 ? qsTr("Getting ready…")
            : root.running && tracker.hidden ? qsTr("Out of sight. Looking for it…")
            : root.running ? qsTr("Following the subject…")
            : root.mine && tracker.message ? tracker.message
            : project.following ? qsTr("The view follows your subject. Turn the view to place it in the picture.")
            : player.motion === "reading" ? qsTr("Reading the camera's movement…")
            : qsTr("The view keeps a person or an object in the picture.")
    }
    ProgressBar {
        visible: root.running
        Layout.fillWidth: true
        value: tracker.progress
        indeterminate: tracker.progress <= 0
        palette.dark: Theme.accent
        Accessible.name: qsTr("Tracking progress")
    }
    Label {
        visible: root.running && tracker.secondsLeft >= 0
        color: Theme.quiet
        text: tracker.secondsLeft < 90 ? qsTr("About %1 s left").arg(Math.ceil(tracker.secondsLeft))
                                       : qsTr("About %1 min left").arg(Math.round(tracker.secondsLeft / 60))
    }
    Label {
        visible: tracker.onProcessor && (root.running || project.following)
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.quiet
        text: qsTr("The graphics card could not be used, so tracking is slow.")
    }
    PushButton {
        Layout.fillWidth: true
        enabled: root.running || (tracker.ready && !tracker.running)
        opacity: enabled ? 1 : 0.4
        text: root.running ? qsTr("Stop here") : root.picking ? qsTr("Cancel")
            : project.following ? qsTr("Pick again from here") : qsTr("Pick a subject")
        onClicked: root.running ? tracker.stop() : tracker.picking = !root.picking
    }
    ColumnLayout {
        visible: project.following && !root.busy
        Layout.fillWidth: true
        spacing: 8
        LabelledSlider {
            label: qsTr("Calmness"); unit: "%"; from: 0; to: 100
            value: project.followCalm * 100
            onMoved: v => project.followCalm = v / 100
            Layout.fillWidth: true
        }
        PushButton { text: qsTr("Centre the subject"); enabled: !project.subjectCentred; opacity: enabled ? 1 : 0.4; onClicked: project.centreSubject(); Layout.fillWidth: true }
        PushButton { text: qsTr("Turn into keyframes"); onClicked: project.followToKeyframes(); Layout.fillWidth: true }
        PushButton { text: qsTr("Stop following"); onClicked: project.stopFollowing(); Layout.fillWidth: true }
    }
}
