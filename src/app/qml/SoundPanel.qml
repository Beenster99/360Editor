import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// How loud the clip itself is.
ColumnLayout {
    id: root
    spacing: 10
    signal musicWanted()
    signal wordsWanted()
    readonly property real volume: { project.settingsVersion; return project.setting("volume", 1) }
    readonly property bool muted: { project.settingsVersion; return project.setting("muted", false) }
    readonly property int link: { project.settingsVersion; return project.previewing ? 0 : project.setting("soundLink", 0) }
    Label { text: qsTr("Sound of this clip"); color: Theme.text; font.bold: true }
    Label {
        visible: root.link > 0
        text: qsTr("This sound is on a row of its own under the video. Click it there to change it.")
        color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true
    }
    PushButton { visible: root.link > 0; text: qsTr("Put the sound back into the clip"); onClicked: project.joinSound(root.link); Layout.fillWidth: true }
    LabelledSlider {
        label: qsTr("Volume"); unit: "%"; from: 0; to: 200
        visible: !root.link
        enabled: !root.muted
        value: root.volume * 100
        onMoved: v => project.setSetting("volume", Math.abs(v - 100) < 4 ? 1 : Math.round(v) / 100)
        Layout.fillWidth: true
    }
    Tick { visible: !root.link; text: qsTr("Mute"); checked: root.muted; onToggled: project.setSetting("muted", checked) }
    PushButton {
        visible: !root.link && !project.previewing
        enabled: { project.settingsVersion; return project.canSplitSound(project.section) }
        text: qsTr("Split the sound from the picture"); onClicked: project.splitSound(project.section); Layout.fillWidth: true
    }
    // The clip's sound is read again after a change, so that waits until the slider rests.
    component Cleaning: LabelledSlider {
        id: cleaning
        property string name
        readonly property real chosen: { project.settingsVersion; return project.setting(name, 0) }
        property real wanted: -1
        unit: "%"; from: 0; to: 100
        value: (wanted < 0 ? chosen : wanted) * 100
        onMoved: v => { wanted = v < 3 ? 0 : Math.round(v) / 100; rest.restart() }
        Timer { id: rest; interval: 300; onTriggered: { const v = cleaning.wanted; cleaning.wanted = -1; project.setSetting(cleaning.name, v) } }
        visible: !root.link
        enabled: !root.muted
        Layout.fillWidth: true
    }
    Label { visible: !root.link; text: qsTr("Clean up"); color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    Cleaning { name: "clean.wind"; label: qsTr("Take out wind") }
    Cleaning { name: "clean.others"; label: qsTr("Keep only voices") }
    Label { visible: !root.link; text: qsTr("The first takes out the roar of wind and keeps voices, engines and the rest. The second makes everything but voices softer."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    PushButton { visible: project.sectionCount > 1 && !project.previewing && !root.link; text: qsTr("Use for every section"); onClicked: project.soundEverywhere(); Layout.fillWidth: true }
    Label { text: qsTr("Music"); color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    Label { text: qsTr("Plays under the whole video, on a row of its own."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    PushButton { text: qsTr("Add music…"); enabled: project.sectionCount > 0; onClicked: root.musicWanted(); Layout.fillWidth: true }
    Label { text: qsTr("What is said"); color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    Label { text: qsTr("Writes down every word. Cut the video by its words, and show them as captions."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    PushButton { text: qsTr("Open the transcript"); onClicked: root.wordsWanted(); Layout.fillWidth: true }
}
