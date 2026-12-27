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
    Label { text: qsTr("Sound of this clip"); color: Theme.text; font.bold: true }
    LabelledSlider {
        label: qsTr("Volume"); unit: "%"; from: 0; to: 200
        enabled: !root.muted
        value: root.volume * 100
        onMoved: v => project.setSetting("volume", Math.abs(v - 100) < 4 ? 1 : Math.round(v) / 100)
        Layout.fillWidth: true
    }
    Tick { text: qsTr("Mute"); checked: root.muted; onToggled: project.setSetting("muted", checked) }
    PushButton { visible: project.sectionCount > 1 && !project.previewing; text: qsTr("Use for every section"); onClicked: project.soundEverywhere(); Layout.fillWidth: true }
    Label { text: qsTr("Music"); color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    Label { text: qsTr("Plays under the whole video, on a row of its own."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    PushButton { text: qsTr("Add music…"); enabled: project.sectionCount > 0; onClicked: root.musicWanted(); Layout.fillWidth: true }
    Label { text: qsTr("What is said"); color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    Label { text: qsTr("Writes down every word. Cut the video by its words, and show them as captions."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    PushButton { text: qsTr("Open the transcript"); onClicked: root.wordsWanted(); Layout.fillWidth: true }
}
