import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Turns the view to whoever speaks, and elsewhere in between.
ColumnLayout {
    id: root
    spacing: 8
    property bool details: false
    readonly property var chosen: voice.settings
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 6 }

    Label { text: qsTr("Turn to me when I speak"); color: Theme.text; font.bold: true }
    Quiet { visible: !voice.heard && !voice.running; text: qsTr("Finds where you speak in the clip's sound, also with wind and engine noise, and turns the view to you.") }
    Quiet { visible: voice.running; text: qsTr("Listening to the clip…") }
    ProgressBar { visible: voice.running; Layout.fillWidth: true; value: voice.progress; palette.dark: Theme.accent; Accessible.name: qsTr("Listening progress") }
    PushButton {
        visible: !voice.heard || voice.running
        Layout.fillWidth: true
        enabled: voice.ready
        text: voice.running ? qsTr("Stop listening") : qsTr("Find my voice")
        onClicked: voice.running ? voice.stop() : voice.listen()
    }

    ColumnLayout {
        visible: voice.heard && !voice.running
        Layout.fillWidth: true
        spacing: 8
        Quiet {
            readonly property int whole: Math.round(voice.seconds)
            text: voice.count === 0 ? qsTr("No speech found. Try a higher sensitivity.")
                : (voice.count === 1 ? qsTr("Speech in 1 place") : qsTr("Speech in %1 places").arg(voice.count)) + ", " + qsTr("%1 in all.").arg(Math.floor(whole / 60) + ":" + String(whole % 60).padStart(2, "0"))
                  + " " + qsTr("Click one on the timeline to leave it out.")
        }
        LabelledSlider { label: qsTr("Sensitivity"); unit: "%"; from: 0; to: 100; value: root.chosen.sensitivity * 100; onMoved: v => voice.set("sensitivity", Math.round(v) / 100); Layout.fillWidth: true }

        Heading { text: qsTr("When I speak") }
        Quiet { text: voice.speaker ? qsTr("View: %1").arg(voice.speaker) : qsTr("Turn the picture until you see yourself, then:") }
        PushButton { text: voice.speaker ? qsTr("Use this view of me instead") : qsTr("This is me"); highlighted: !voice.speaker; onClicked: voice.speakerHere(); Layout.fillWidth: true }
        PushButton { visible: project.following; text: qsTr("I am the tracked subject"); onClicked: voice.speakerTracked(); Layout.fillWidth: true }

        Heading { text: qsTr("When nobody speaks") }
        Repeater {
            model: voice.others
            RowLayout {
                required property int index
                required property string modelData
                Label { text: modelData; color: Theme.text; Layout.fillWidth: true; leftPadding: 4 }
                IconButton { visible: voice.others.length > 1; symbol: "clear"; implicitHeight: 28; tip: qsTr("Remove view %1").arg(index + 1); onClicked: voice.removeOther(index) }
            }
        }
        Quiet { visible: voice.others.length > 1; text: qsTr("These take turns.") }
        PushButton { text: qsTr("Add this view"); onClicked: voice.addOther(); Layout.fillWidth: true }

        Heading { text: qsTr("How it turns") }
        RowLayout {
            Layout.fillWidth: true
            PushButton { text: qsTr("Sweep"); highlighted: !root.chosen.cut; onClicked: voice.set("cut", false); Layout.fillWidth: true; Layout.preferredWidth: 1 }
            PushButton { text: qsTr("Cut"); highlighted: root.chosen.cut; onClicked: voice.set("cut", true); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
        PushButton { text: root.details ? qsTr("Hide timing") : qsTr("Timing…"); onClicked: root.details = !root.details; Layout.fillWidth: true }
        ColumnLayout {
            visible: root.details
            Layout.fillWidth: true
            spacing: 8
            component Seconds: LabelledSlider {
                property string name
                unit: qsTr(" s"); decimals: 1
                value: root.chosen[name]
                onMoved: v => voice.set(name, Math.round(v * 10) / 10)
                Layout.fillWidth: true
            }
            Seconds { visible: !root.chosen.cut; name: "turn"; label: qsTr("A sweep takes"); from: 0.4; to: 4 }
            Seconds { visible: !root.chosen.cut; name: "before"; label: qsTr("Starts before the first word"); from: 0; to: 3 }
            Seconds { name: "pause"; label: qsTr("Ignore pauses shorter than"); from: 0.5; to: 10 }
            Seconds { name: "shortest"; label: qsTr("Hold each view at least"); from: 1; to: 15 }
            Seconds { visible: voice.others.length > 1; name: "longest"; label: qsTr("Change view in long silences after"); from: 5; to: 60 }
        }
        Quiet { visible: voice.speaker && (project.keyCount > 0 || project.following) && !voice.message; text: qsTr("This replaces the camera moves of this clip.") }
        PushButton { text: qsTr("Make the camera moves"); highlighted: enabled; enabled: voice.ready && voice.speaker !== ""; onClicked: voice.make(); Layout.fillWidth: true; Layout.topMargin: 4 }
    }
    Label { visible: text; text: voice.message; color: voice.failed ? Theme.warning : Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
}
