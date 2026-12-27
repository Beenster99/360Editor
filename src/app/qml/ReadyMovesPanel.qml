import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Ready-made camera moves, and a view that looks where the camera is going.
ColumnLayout {
    id: root
    spacing: 8
    property real seconds: 2
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }

    Label { text: qsTr("Ready-made moves"); color: Theme.text; font.bold: true }
    GridLayout {
        columns: 2
        columnSpacing: 8; rowSpacing: 8
        Repeater {
            // In the order of e360::ReadyMove.
            model: [
                { name: qsTr("Barrel roll"), about: qsTr("Turns the picture over once, from the playhead on") },
                { name: qsTr("Full turn"), about: qsTr("Looks all the way round once, from the playhead on") },
                { name: qsTr("Open as planet"), about: qsTr("Starts as a tiny planet and flies down to your view") },
                { name: qsTr("End as planet"), about: qsTr("Flies up at the end, until all you see is a tiny planet") }
            ]
            PushButton {
                required property var modelData
                required property int index
                text: modelData.name
                enabled: index === 0 || !project.following
                opacity: enabled ? 1 : 0.4
                Accessible.description: modelData.about
                ToolTip { text: parent.modelData.about; visible: parent.hovered; delay: 500 }
                onClicked: project.addReadyMove(index, root.seconds, otherWay.checked)
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
        }
    }
    LabelledSlider { label: qsTr("How long it takes"); unit: " s"; decimals: 1; from: 0.5; to: 6; value: root.seconds; onMoved: v => root.seconds = Math.round(v * 10) / 10; Layout.fillWidth: true }
    Tick { id: otherWay; text: qsTr("Turn to the left"); Layout.fillWidth: true }
    Quiet { visible: project.following; text: qsTr("While the view follows something, only the barrel roll can be added.") }

    PushButton {
        enabled: travel.running || travel.ready
        opacity: enabled ? 1 : 0.4
        text: travel.running ? qsTr("Stop looking") : qsTr("Look where I'm going")
        onClicked: travel.running ? travel.stop() : travel.find()
        Layout.fillWidth: true; Layout.topMargin: 4
    }
    ProgressBar { visible: travel.running; Layout.fillWidth: true; value: travel.progress; indeterminate: travel.progress <= 0; palette.dark: Theme.accent; Accessible.name: qsTr("Progress of looking") }
    Label {
        color: travel.failed ? Theme.warning : Theme.quiet
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        text: travel.running ? qsTr("Watching what goes past…")
            : travel.message ? travel.message
            : player.motion === "none" ? qsTr("This clip has no motion data, so the app can't tell which way it travels.")
            : qsTr("Keeps the view on the way ahead, wherever the camera itself points.")
    }
}
