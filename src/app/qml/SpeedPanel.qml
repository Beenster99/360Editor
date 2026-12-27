import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// How fast this section of the timeline plays.
ColumnLayout {
    id: root
    spacing: 8
    readonly property bool usable: project.section >= 0
    readonly property bool changing: project.speed !== project.speedAtEnd
    property bool ramp: false  // both sliders show, also while they happen to be equal
    readonly property int section: project.section
    onSectionChanged: ramp = false

    // The slider runs evenly from 0.1 to 16 times, and holds on to whole and half speeds.
    component SpeedSlider: ColumnLayout {
        id: pick
        property string label
        property real speed
        signal moved(real speed)
        spacing: 2
        RowLayout {
            Label { text: pick.label; color: Theme.quiet; Layout.fillWidth: true }
            Label { text: Number(pick.speed.toFixed(2)) + "×"; color: Theme.text }
        }
        SlimSlider {
            Layout.fillWidth: true
            Accessible.name: pick.label
            from: Math.log2(0.1); to: 4
            value: Math.log2(pick.speed)
            onMoved: {
                const v = Math.pow(2, value), near = [0.1, 0.25, 0.5, 1, 2, 4, 8, 16].find(s => Math.abs(Math.log2(s) - value) < 0.12)
                pick.moved(near ?? Math.round(v * 20) / 20)
                value = Qt.binding(() => Math.log2(pick.speed))
            }
        }
    }

    Label { text: qsTr("Speed"); color: Theme.text; font.bold: true }
    Label { visible: !root.usable; text: qsTr("Add the clip to the timeline to change its speed."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    GridLayout {
        visible: root.usable
        columns: 3; columnSpacing: 8; rowSpacing: 8
        Layout.fillWidth: true
        Repeater {
            model: [0.25, 0.5, 1, 2, 4, 8]
            PushButton {
                required property real modelData
                text: modelData + "×"
                highlighted: !root.changing && Math.abs(project.speed - modelData) < 0.001
                onClicked: { root.ramp = false; project.setSpeed(modelData, modelData) }
                Layout.fillWidth: true; Layout.preferredWidth: 1
            }
        }
    }
    SpeedSlider {
        visible: root.usable
        label: root.ramp || root.changing ? qsTr("At the start") : qsTr("Speed")
        speed: project.speed
        onMoved: s => project.setSpeed(s, root.ramp || root.changing ? project.speedAtEnd : s)
        Layout.fillWidth: true
    }
    SpeedSlider {
        visible: root.usable && (root.ramp || root.changing)
        label: qsTr("At the end")
        speed: project.speedAtEnd
        onMoved: s => { root.ramp = true; project.setSpeed(project.speed, s) }
        Layout.fillWidth: true
    }
    Tick {
        visible: root.usable
        text: qsTr("Speed up or slow down on the way")
        checked: root.ramp || root.changing
        onToggled: {
            root.ramp = checked
            if (!checked) project.setSpeed(project.speed, project.speed)
            checked = Qt.binding(() => root.ramp || root.changing)
        }
    }
    Tick {
        visible: root.usable
        text: qsTr("Make extra frames for slow motion")
        checked: { project.settingsVersion; return project.setting("extraFrames", false) === true }
        onToggled: {
            if (checked) project.setSetting("extraFrames", true)
            else project.clearSettings("extraFrames")
            checked = Qt.binding(() => { project.settingsVersion; return project.setting("extraFrames", false) === true })
        }
    }
    Label {
        visible: root.usable
        text: qsTr("Fills in the pictures that slow motion lacks, so it looks smooth. You see them in the exported video, not here.")
        color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true
    }
}
