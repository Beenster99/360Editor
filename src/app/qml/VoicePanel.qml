import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Voice tracking: turns the view to whoever speaks, one person or two, and elsewhere in between. Four steps, top to bottom.
ColumnLayout {
    id: root
    spacing: 8
    property bool details: false
    readonly property var chosen: voice.settings
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 8 }
    component Listening: ProgressBar { Layout.fillWidth: true; value: voice.progress; palette.dark: Theme.accent; Accessible.name: qsTr("Listening progress") }

    Label { text: qsTr("Voice tracking"); color: Theme.text; font.bold: true }
    Quiet { visible: !voice.heard && !voice.running; text: qsTr("Turns the view to whoever is speaking: you, or you and someone else. In between it looks forwards or backwards. It also hears voices in wind and engine noise.") }
    Quiet { visible: !voice.heard && voice.running; text: qsTr("Listening to the clip…") }
    Listening { visible: !voice.heard && voice.running }
    PushButton {
        visible: !voice.heard
        Layout.fillWidth: true
        enabled: voice.ready
        highlighted: enabled && !voice.running
        text: voice.running ? qsTr("Stop listening") : qsTr("Start voice tracking")
        onClicked: voice.running ? voice.stop() : voice.listen()
    }

    ColumnLayout {
        visible: voice.heard
        Layout.fillWidth: true
        spacing: 8
        Quiet {
            readonly property int whole: Math.round(voice.seconds)
            text: voice.count === 0 ? qsTr("No speech found. Try a higher sensitivity, under More options.")
                : (voice.count === 1 ? qsTr("Speech in 1 place") : qsTr("Speech in %1 places").arg(voice.count)) + ", " + qsTr("%1 in all.").arg(Math.floor(whole / 60) + ":" + String(whole % 60).padStart(2, "0"))
                  + " " + (voice.two ? qsTr("Click one on the timeline to change who speaks.") : qsTr("Click one on the timeline to leave it out."))
        }

        Heading { text: qsTr("Person 1") }
        SpeakerCard { person: 1; Layout.fillWidth: true }

        RowLayout {
            Layout.topMargin: 8
            Label { text: voice.two ? qsTr("Person 2") : qsTr("Person 2 (optional)"); color: Theme.text; font.bold: true; Layout.fillWidth: true }
            IconButton { visible: voice.two; symbol: "clear"; implicitHeight: 28; tip: qsTr("Remove person 2"); onClicked: voice.two = false }
        }
        PushButton { visible: !voice.two; text: qsTr("Add person 2"); enabled: !voice.running; onClicked: voice.two = true; Layout.fillWidth: true }
        ColumnLayout {
            visible: voice.two
            Layout.fillWidth: true
            spacing: 8
            SpeakerCard { person: 2; Layout.fillWidth: true }
            Quiet { visible: voice.running; text: qsTr("Telling the two voices apart…") }
            Listening { visible: voice.running }
            PushButton { visible: !voice.told; text: voice.running ? qsTr("Stop listening") : qsTr("Tell the voices apart"); onClicked: voice.running ? voice.stop() : voice.tellVoices(); Layout.fillWidth: true }
            Quiet {
                visible: voice.told
                color: voice.alike ? Theme.warning : Theme.quiet
                text: voice.alike ? qsTr("The two voices sound much alike, so check who speaks when. Click a stretch on the timeline to correct it. The app learns from that.")
                    : qsTr("Person 1 speaks %1 times, person 2 %2 times. If the app has a stretch wrong, click it on the timeline.").arg(voice.people[0].count).arg(voice.people[1].count)
            }
            PushButton { visible: voice.told; text: qsTr("Swap the two voices"); onClicked: voice.swapVoices(); Layout.fillWidth: true }
        }

        Heading { text: qsTr("When nobody speaks") }
        RowLayout {
            Layout.fillWidth: true
            Tick { text: qsTr("Forwards"); checked: voice.forwards; onToggled: { voice.show(false, checked); checked = Qt.binding(() => voice.forwards) }
                   Layout.fillWidth: true; Layout.preferredWidth: 1 }
            Tick { text: qsTr("Backwards"); checked: voice.backwards; onToggled: { voice.show(true, checked); checked = Qt.binding(() => voice.backwards) }
                   Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
        Repeater {
            model: voice.ownOthers
            RowLayout {
                required property var modelData
                Label { text: modelData.name; color: Theme.text; Layout.fillWidth: true; leftPadding: 4 }
                IconButton { visible: voice.others.length > 1; symbol: "clear"; implicitHeight: 28; tip: qsTr("Remove this view"); onClicked: voice.removeOther(modelData.index) }
            }
        }
        Quiet { visible: voice.others.length > 1; text: qsTr("These take turns.") }

        PushButton { text: root.details ? qsTr("Fewer options") : qsTr("More options…"); onClicked: root.details = !root.details; Layout.fillWidth: true }
        ColumnLayout {
            visible: root.details
            Layout.fillWidth: true
            spacing: 8
            PushButton { text: qsTr("Add this view for when nobody speaks"); onClicked: voice.addOther(); Layout.fillWidth: true }
            LabelledSlider { label: qsTr("Sensitivity"); unit: "%"; from: 0; to: 100; value: root.chosen.sensitivity * 100; onMoved: v => voice.set("sensitivity", Math.round(v) / 100); Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true
                PushButton { text: qsTr("Sweep"); highlighted: !root.chosen.cut; onClicked: voice.set("cut", false); Layout.fillWidth: true; Layout.preferredWidth: 1 }
                PushButton { text: qsTr("Cut"); highlighted: root.chosen.cut; onClicked: voice.set("cut", true); Layout.fillWidth: true; Layout.preferredWidth: 1 }
            }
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

        Quiet { visible: voice.complete && (project.keyCount > 0 || project.following) && !voice.message; text: qsTr("This replaces the camera moves of this clip.") }
        PushButton { text: qsTr("Add keyframes to timeline"); highlighted: enabled; enabled: voice.ready && voice.complete && !voice.running && !tracker.running; onClicked: voice.make(); Layout.fillWidth: true; Layout.topMargin: 4 }
    }
    Label { visible: text; text: voice.message; color: voice.failed ? Theme.warning : Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
}
