import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The settings of the chosen piece of music, or sound that was split from a clip.
ColumnLayout {
    id: root
    readonly property int index: project.music
    readonly property var piece: project.musics[index] ?? ({ name: "", volume: 1, fadeIn: 0, fadeOut: 0, from: 0, whole: 0, seconds: 0, problem: "", reading: false, link: 0, wind: 0, others: 0 })
    readonly property bool ofClip: piece.link > 0
    function set(values) { project.setMusic(index, values) }
    property bool beat: false  // the page about its beat shows
    spacing: 10
    Label { text: root.piece.name; color: Theme.text; font.bold: true; elide: Text.ElideMiddle; Layout.fillWidth: true }
    Label {
        text: root.piece.problem || (root.piece.reading ? (root.ofClip ? qsTr("Reading the sound…") : qsTr("Reading the file…")) : qsTr("Plays %1 s of %2 s").arg(root.piece.seconds.toFixed(1)).arg(root.piece.whole.toFixed(1)))
        color: root.piece.problem ? Theme.warning : Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true
    }
    RowLayout {
        visible: !root.ofClip
        spacing: 6
        PushButton { text: qsTr("Volume and fades"); highlighted: !root.beat; onClicked: root.beat = false; Layout.fillWidth: true; Layout.preferredWidth: 3 }
        PushButton { text: qsTr("Beat"); highlighted: root.beat; onClicked: root.beat = true; Layout.fillWidth: true; Layout.preferredWidth: 2 }
    }
    BeatPanel { visible: root.beat && !root.ofClip; Layout.fillWidth: true }
    ColumnLayout {
        visible: !root.beat || root.ofClip
        spacing: 10
        Layout.fillWidth: true
        LabelledSlider { label: qsTr("Volume"); unit: "%"; from: 0; to: 200; value: root.piece.volume * 100; onMoved: v => root.set({ volume: Math.abs(v - 100) < 4 ? 1 : Math.round(v) / 100 }); Layout.fillWidth: true }
        LabelledSlider { label: qsTr("Fades in"); unit: qsTr(" s"); decimals: 1; from: 0; to: 10; value: root.piece.fadeIn; onMoved: v => root.set({ fadeIn: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
        LabelledSlider { label: qsTr("Fades out"); unit: qsTr(" s"); decimals: 1; from: 0; to: 10; value: root.piece.fadeOut; onMoved: v => root.set({ fadeOut: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
        // It is worked out again after a change, so that waits until the slider rests.
        component Cleaning: LabelledSlider {
            id: cleaning
            property string name
            property real wanted: -1
            visible: root.ofClip
            unit: "%"; from: 0; to: 100
            value: (wanted < 0 ? root.piece[name] ?? 0 : wanted) * 100
            onMoved: v => { wanted = v < 3 ? 0 : Math.round(v) / 100; rest.restart() }
            Timer { id: rest; interval: 300; onTriggered: { const v = cleaning.wanted; cleaning.wanted = -1; root.set({ [cleaning.name]: v }) } }
            Layout.fillWidth: true
        }
        Cleaning { name: "wind"; label: qsTr("Take out wind") }
        Cleaning { name: "others"; label: qsTr("Keep only voices") }
        LabelledSlider { visible: !root.ofClip; label: qsTr("Skip the first part of the music"); unit: qsTr(" s"); decimals: 1; from: 0; to: Math.max(1, root.piece.whole - 0.2); value: root.piece.from; onMoved: v => root.set({ from: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
        Label { visible: !root.ofClip; text: qsTr("Is the clip too loud for the music? Lower it in the Sound tab of the clip."); color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        PushButton { visible: root.ofClip; text: qsTr("Put the sound back into the clip"); onClicked: project.joinSound(root.piece.link); Layout.fillWidth: true; Layout.topMargin: 8 }
        PushButton { text: root.ofClip ? qsTr("Remove sound") : qsTr("Remove music"); onClicked: project.removeMusic(root.index); Layout.fillWidth: true; Layout.topMargin: root.ofClip ? 0 : 8 }
    }
}
