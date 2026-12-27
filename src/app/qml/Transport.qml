import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The player's controls, right under the picture.
Rectangle {
    id: root
    color: Theme.panel
    implicitHeight: 52
    enabled: player.loaded
    function clockText(s) {
        const f = Math.floor((s % 1) * 100), t = Math.floor(s)
        const two = n => String(n).padStart(2, "0")
        return Math.floor(t / 60) + ":" + two(t % 60) + "." + two(f)
    }
    RowLayout {
        anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 6
        Label { text: root.clockText(project.now); color: Theme.text; font { pixelSize: 14; bold: true; features: { "tnum": 1 } } }
        Label { visible: root.width >= 620; text: "/ " + root.clockText(project.length); color: Theme.quiet; font.features: { "tnum": 1 } }
    }
    RowLayout {
        anchors.centerIn: parent
        spacing: 4
        IconButton { symbol: "start"; tip: qsTr("Go to the start"); onClicked: project.goTo(project.previewing ? project.trimStart : 0) }
        IconButton { symbol: "back"; tip: qsTr("Back one frame"); onClicked: project.step(-1) }
        IconButton {
            symbol: player.playing ? "pause" : "play"
            tip: player.playing ? qsTr("Pause") : qsTr("Play")
            strong: true
            symbolSize: 22
            onClicked: project.togglePlay()
            Layout.preferredWidth: 52; Layout.preferredHeight: 38
        }
        IconButton { symbol: "forward"; tip: qsTr("Forward one frame"); onClicked: project.step(1) }
        IconButton { symbol: "end"; tip: qsTr("Go to the end"); onClicked: project.goTo(project.previewing ? project.trimEnd - (player.fps > 0 ? 1 / player.fps : 0) : project.length) }
    }
    RowLayout {
        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
        spacing: 4
        ComboBox {
            id: shapes
            readonly property var values: ["16:9", "9:16", "1:1"]
            property string label: qsTr("Picture shape")
            Accessible.name: label
            displayText: root.width >= 620 ? currentText : values[currentIndex]
            ToolTip.text: qsTr("Picture shape"); ToolTip.visible: hovered && !popup.visible; ToolTip.delay: 500
            model: [qsTr("16:9 wide"), qsTr("9:16 phone"), qsTr("1:1 square")]
            currentIndex: values.indexOf(project.shape)
            onActivated: index => { project.shape = values[index]; currentIndex = Qt.binding(() => values.indexOf(project.shape)) }
            Layout.preferredWidth: root.width >= 780 ? 118 : root.width >= 620 ? 108 : 78; Layout.preferredHeight: 34
        }
        IconButton {
            property real before: 1
            symbol: player.volume > 0 ? "volume" : "muted"
            tip: player.volume > 0 ? qsTr("Turn the sound off") : qsTr("Turn the sound on")
            onClicked: if (player.volume > 0) { before = player.volume; player.volume = 0 } else player.volume = before
        }
        SlimSlider { visible: root.width >= 780; Accessible.name: qsTr("Volume"); value: player.volume; onMoved: player.volume = value; Layout.preferredWidth: 90 }
    }
}
