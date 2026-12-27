import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The settings of the chosen piece of music.
ColumnLayout {
    id: root
    readonly property int index: project.music
    readonly property var piece: project.musics[index] ?? ({ name: "", volume: 1, fadeIn: 0, fadeOut: 0, from: 0, whole: 0, seconds: 0, problem: "", reading: false })
    function set(values) { project.setMusic(index, values) }
    property bool beat: false  // the page about its beat shows
    spacing: 10
    Label { text: root.piece.name; color: Theme.text; font.bold: true; elide: Text.ElideMiddle; Layout.fillWidth: true }
    Label {
        text: root.piece.problem || (root.piece.reading ? qsTr("Reading the file…") : qsTr("Plays %1 s of %2 s").arg(root.piece.seconds.toFixed(1)).arg(root.piece.whole.toFixed(1)))
        color: root.piece.problem ? Theme.warning : Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true
    }
    RowLayout {
        spacing: 6
        PushButton { text: qsTr("Volume and fades"); highlighted: !root.beat; onClicked: root.beat = false; Layout.fillWidth: true; Layout.preferredWidth: 3 }
        PushButton { text: qsTr("Beat"); highlighted: root.beat; onClicked: root.beat = true; Layout.fillWidth: true; Layout.preferredWidth: 2 }
    }
    BeatPanel { visible: root.beat; Layout.fillWidth: true }
    ColumnLayout {
        visible: !root.beat
        spacing: 10
        Layout.fillWidth: true
        LabelledSlider { label: qsTr("Volume"); unit: "%"; from: 0; to: 200; value: root.piece.volume * 100; onMoved: v => root.set({ volume: Math.abs(v - 100) < 4 ? 1 : Math.round(v) / 100 }); Layout.fillWidth: true }
        LabelledSlider { label: qsTr("Fades in"); unit: qsTr(" s"); decimals: 1; from: 0; to: 10; value: root.piece.fadeIn; onMoved: v => root.set({ fadeIn: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
        LabelledSlider { label: qsTr("Fades out"); unit: qsTr(" s"); decimals: 1; from: 0; to: 10; value: root.piece.fadeOut; onMoved: v => root.set({ fadeOut: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
        LabelledSlider { label: qsTr("Skip the first part of the music"); unit: qsTr(" s"); decimals: 1; from: 0; to: Math.max(1, root.piece.whole - 0.2); value: root.piece.from; onMoved: v => root.set({ from: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
        Label { text: qsTr("Is the clip too loud for the music? Lower it in the Sound tab of the clip."); color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        PushButton { text: qsTr("Remove music"); onClicked: project.removeMusic(root.index); Layout.fillWidth: true; Layout.topMargin: 8 }
    }
}
