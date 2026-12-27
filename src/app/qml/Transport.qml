import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

Rectangle {
    id: root
    color: Theme.panel
    implicitHeight: column.implicitHeight + 2 * Theme.gap
    enabled: player.loaded
    function clockText(s) {
        const f = Math.floor((s % 1) * 100), t = Math.floor(s)
        const two = n => String(n).padStart(2, "0")
        return Math.floor(t / 60) + ":" + two(t % 60) + "." + two(f)
    }
    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Theme.gap }
        Slider {
            id: timeline
            Layout.fillWidth: true
            Accessible.name: qsTr("Position in the clip")
            from: 0
            to: Math.max(0.01, player.duration)
            palette.dark: Theme.accent
            palette.midlight: Theme.line; palette.window: Theme.text; palette.light: "white"
            property bool wasPlaying: false
            onPressedChanged: {
                if (pressed) { wasPlaying = player.playing; player.pause() }
                else { player.seek(value); if (wasPlaying) player.play() }
            }
            onMoved: player.seek(value, true)
            Binding { target: timeline; property: "value"; value: player.position; when: !timeline.pressed }
        }
        RowLayout {
            spacing: 8
            Button { text: "◀|"; Accessible.name: qsTr("Back one frame"); ToolTip.text: qsTr("Back one frame (Left arrow)"); ToolTip.visible: hovered; onClicked: player.step(-1); Layout.preferredWidth: 44 }
            Button { text: player.playing ? qsTr("Pause") : qsTr("Play"); ToolTip.text: qsTr("Space"); ToolTip.visible: hovered; onClicked: project.togglePlay(); Layout.preferredWidth: 84 }
            Button { text: "|▶"; Accessible.name: qsTr("Forward one frame"); ToolTip.text: qsTr("Forward one frame (Right arrow)"); ToolTip.visible: hovered; onClicked: player.step(1); Layout.preferredWidth: 44 }
            Label { text: root.clockText(player.position) + " / " + root.clockText(player.duration); color: Theme.text; font.features: { "tnum": 1 } }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("Volume"); color: Theme.quiet }
            Slider { Accessible.name: qsTr("Volume"); value: player.volume; onMoved: player.volume = value; palette.dark: Theme.accent; palette.midlight: Theme.line; palette.window: Theme.text; palette.light: "white"; Layout.preferredWidth: 120 }
        }
    }
}
