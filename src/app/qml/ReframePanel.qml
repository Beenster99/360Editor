import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The app looks through the clip and suggests camera moves.
ColumnLayout {
    id: root
    spacing: 8
    readonly property var chosen: reframe.settings
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Choice: Tick { property string name; checked: root.chosen[name]; onToggled: reframe.set(name, checked); Layout.fillWidth: true }

    Label { text: qsTr("Suggest camera moves"); color: Theme.text; font.bold: true }
    Quiet {
        text: reframe.running ? qsTr("Looking all the way round…")
            : reframe.looked ? reframe.found
            : qsTr("Looks through the clip for who and what is around you, and turns the view to them in between looking ahead.")
    }
    ProgressBar { visible: reframe.running; Layout.fillWidth: true; value: reframe.progress; indeterminate: reframe.progress <= 0; palette.dark: Theme.accent; Accessible.name: qsTr("Progress of looking") }
    Quiet {
        visible: reframe.running && reframe.secondsLeft >= 0
        text: reframe.secondsLeft < 90 ? qsTr("About %1 s left").arg(Math.ceil(reframe.secondsLeft)) : qsTr("About %1 min left").arg(Math.round(reframe.secondsLeft / 60))
    }
    Quiet { visible: reframe.running && reframe.onProcessor; text: qsTr("The graphics card could not be used, so this is slow.") }
    ColumnLayout {
        visible: !reframe.running
        Layout.fillWidth: true
        spacing: 0
        Label { text: qsTr("Look at"); color: Theme.quiet }
        Choice { name: "riders"; text: qsTr("Motorbikes and bicycles") }
        Choice { name: "people"; text: qsTr("People") }
        Choice { name: "animals"; text: qsTr("Animals") }
        Choice { name: "vehicles"; text: qsTr("Cars and lorries") }
        Choice { name: "me"; text: qsTr("Me, now and then") }
        Choice { visible: voice.heard && voice.people[0].placed; name: "speech"; text: qsTr("Whoever speaks, from voice tracking") }
        LabelledSlider { label: qsTr("Looks around"); unit: "%"; from: 0; to: 100; value: root.chosen.lively * 100; onMoved: v => reframe.set("lively", Math.round(v) / 100); Layout.fillWidth: true; Layout.topMargin: 6 }
    }
    Quiet { visible: !reframe.running && (project.keyCount > 0 || project.following) && !reframe.message; text: qsTr("This replaces the camera moves of this clip.") }
    PushButton {
        Layout.fillWidth: true
        enabled: reframe.ready
        text: reframe.running ? qsTr("Stop looking") : reframe.looked ? qsTr("Suggest again") : qsTr("Suggest moves")
        onClicked: reframe.running ? reframe.stop() : reframe.suggest()
    }
    Label { visible: text; text: reframe.message; color: reframe.failed ? Theme.warning : Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
}
