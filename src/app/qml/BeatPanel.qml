import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The beat of the chosen piece of music, and cuts and camera moves that land on it.
ColumnLayout {
    id: root
    readonly property int index: project.music
    readonly property var piece: project.musics[index] ?? ({ beat: false, beatRate: 0, beatShift: 0, problem: "", reading: false })
    readonly property int rate: piece.beatRate
    function set(values) { project.setMusic(index, values) }
    spacing: 8
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }

    Quiet { visible: !root.piece.beat; text: qsTr("Finds the beat of the music, so that cuts and camera moves can land on it.") }
    PushButton { visible: !root.piece.beat; enabled: !root.piece.problem; text: qsTr("Find the beat"); onClicked: root.set({ beat: true }); Layout.fillWidth: true }
    ProgressBar { visible: rhythm.running; value: rhythm.progress; indeterminate: rhythm.progress <= 0; palette.dark: Theme.accent; Accessible.name: qsTr("Progress of listening"); Layout.fillWidth: true }
    Label { visible: root.piece.beat && text; text: rhythm.problem; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
    PushButton { visible: rhythm.running; text: qsTr("Stop listening"); onClicked: root.set({ beat: false }); Layout.fillWidth: true }
    Tick { visible: root.piece.beat && !rhythm.running; text: rhythm.found ? qsTr("%1 beats a minute, %2 in a bar").arg(Math.round(rhythm.tempo)).arg(rhythm.perBar) : qsTr("Beat"); checked: root.piece.beat; onToggled: root.set({ beat: false }); Layout.fillWidth: true }

    ColumnLayout {
        visible: root.piece.beat && rhythm.found
        spacing: 8
        Layout.fillWidth: true
        Label { text: qsTr("Move the cuts"); color: Theme.quiet }
        RowLayout {
            spacing: 6
            PushButton { text: qsTr("To the beat"); onClicked: rhythm.moveCuts(false); Layout.fillWidth: true; Layout.preferredWidth: 1 }
            PushButton { text: qsTr("To the bar"); onClicked: rhythm.moveCuts(true); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
        Label { text: qsTr("Every section as long as"); color: Theme.quiet; Layout.topMargin: 6 }
        RowLayout {
            spacing: 6
            Repeater {
                model: [{ count: 2, bars: false, words: qsTr("2 beats") }, { count: 1, bars: true, words: qsTr("1 bar") },
                        { count: 2, bars: true, words: qsTr("2 bars") }, { count: 4, bars: true, words: qsTr("4 bars") }]
                PushButton { required property var modelData; leftPadding: 4; rightPadding: 4; text: modelData.words; onClicked: rhythm.evenSections(modelData.count, modelData.bars); Layout.fillWidth: true; Layout.preferredWidth: 1 }
            }
        }
        Label { text: qsTr("Camera moves"); color: Theme.quiet; Layout.topMargin: 6 }
        PushButton { text: qsTr("Move keyframes to the beat"); onClicked: rhythm.moveKeyframes(); Layout.fillWidth: true }
        Label { visible: text; text: rhythm.message; color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Label { text: qsTr("If it is counted wrongly"); color: Theme.quiet; Layout.topMargin: 6 }
        RowLayout {
            spacing: 6
            PushButton { text: qsTr("Half as many"); enabled: root.rate > -1; onClicked: root.set({ beatRate: root.rate - 1 }); Layout.fillWidth: true; Layout.preferredWidth: 1 }
            PushButton { text: qsTr("Twice as many"); enabled: root.rate < 1; onClicked: root.set({ beatRate: root.rate + 1 }); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
        PushButton {
            text: qsTr("Start the bars one beat later")
            // Round and round, by the beats as they were heard.
            onClicked: root.set({ beatShift: (root.piece.beatShift + 1) % Math.max(2, Math.round(rhythm.perBar / Math.pow(2, root.rate))) })
            Layout.fillWidth: true
        }
    }
}
