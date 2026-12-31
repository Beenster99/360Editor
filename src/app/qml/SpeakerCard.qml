import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Where one of the people who speak is: always in the same place, or followed.
ColumnLayout {
    id: root
    required property int person
    readonly property var info: voice.people[person - 1]
    property int wish: -1  // what was clicked here, until it is so
    readonly property bool follow: wish >= 0 ? wish === 1 : info.tracked
    readonly property bool settled: info.placed && info.tracked === follow
    readonly property bool picking: tracker.picking && tracker.person === person
    readonly property bool running: tracker.running && tracker.person === person
    spacing: 8
    onInfoChanged: if (info.placed && info.tracked === (wish === 1)) wish = -1
    Connections { target: project; function onSectionChanged() { root.wish = -1 } }
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }

    RowLayout {
        Layout.fillWidth: true
        enabled: !tracker.running
        PushButton { text: qsTr("Static framing"); highlighted: !root.follow; onClicked: root.wish = 0; Layout.fillWidth: true; Layout.preferredWidth: 1; Accessible.name: qsTr("Static framing of person %1").arg(root.person) }
        PushButton { text: qsTr("Auto-tracking"); highlighted: root.follow; onClicked: root.wish = 1; Layout.fillWidth: true; Layout.preferredWidth: 1; Accessible.name: qsTr("Auto-tracking of person %1").arg(root.person) }
    }
    Quiet {
        color: tracker.failed && tracker.person === root.person && tracker.message ? Theme.warning : Theme.quiet
        text: root.picking ? qsTr("Click person %1 in the picture, or drag a box round them.").arg(root.person)
            : root.running ? (tracker.progress <= 0 ? qsTr("Getting ready…") : tracker.hidden ? qsTr("Out of sight. Looking for them…") : qsTr("Following person %1…").arg(root.person))
            : root.follow && tracker.person === root.person && tracker.message ? tracker.message
            : root.settled ? (root.follow ? qsTr("Followed. The view stays on them wherever they go.") : qsTr("View: %1").arg(root.info.where))
            : root.follow ? qsTr("Go to where you first see person %1, then pick them. They are followed from there to the end.").arg(root.person)
            : qsTr("Turn the picture until you see person %1, and zoom as you like.").arg(root.person)
    }
    ProgressBar { visible: root.running; Layout.fillWidth: true; value: tracker.progress; indeterminate: tracker.progress <= 0; palette.dark: Theme.accent; Accessible.name: qsTr("Tracking progress") }
    Quiet { visible: root.running && tracker.secondsLeft >= 0; text: tracker.secondsLeft < 90 ? qsTr("About %1 s left").arg(Math.ceil(tracker.secondsLeft)) : qsTr("About %1 min left").arg(Math.round(tracker.secondsLeft / 60)) }
    PushButton {
        visible: !root.follow
        text: root.settled ? qsTr("Use this view of person %1 instead").arg(root.person) : qsTr("This is person %1").arg(root.person)
        highlighted: !root.settled
        onClicked: voice.personHere(root.person)
        Layout.fillWidth: true
    }
    PushButton {
        visible: root.follow
        enabled: root.running || (tracker.ready && !tracker.running)
        text: root.running ? qsTr("Stop here") : root.picking ? qsTr("Cancel") : root.settled ? qsTr("Pick person %1 again from here").arg(root.person) : qsTr("Pick person %1").arg(root.person)
        highlighted: !root.settled && !root.running && !root.picking
        onClicked: root.running ? tracker.stop() : root.picking ? tracker.picking = false : tracker.pickFor(root.person)
        Layout.fillWidth: true
    }
    PushButton { visible: root.follow && project.following && !tracker.running; text: qsTr("Person %1 is the tracked subject").arg(root.person); onClicked: voice.personTracked(root.person); Layout.fillWidth: true }
    PushButton { visible: root.follow && root.settled && !tracker.running; text: qsTr("Show them as large as now"); onClicked: voice.zoomHere(root.person); Layout.fillWidth: true }
}
