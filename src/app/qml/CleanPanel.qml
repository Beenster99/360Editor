import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Takes out of the picture what nobody wants in it.
ColumnLayout {
    id: root
    spacing: 8
    function setting(name, usual) { project.settingsVersion; return project.setting(name, usual) }
    Label { text: qsTr("Clean up"); color: Theme.text; font.bold: true }
    LabelledSlider {
        label: qsTr("Take out picture noise"); unit: "%"; from: 0; to: 100
        value: root.setting("clean.picture", 0) * 100
        onMoved: v => v < 1 ? project.clearSettings("clean.picture") : project.setSetting("clean.picture", Math.round(v) / 100)
        Layout.fillWidth: true
    }
    ColumnLayout {
        visible: player.is360
        spacing: 8
        Layout.topMargin: 4
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.quiet
            font.pixelSize: 12
            text: shadow.message !== "" ? shadow.message
                : shadow.picking ? qsTr("Drag a box round the shadow in the picture.")
                : shadow.marks > 0 ? qsTr("If the shadow comes back later in the clip, stop there and mark it again.")
                : qsTr("Takes away your own shadow, or that of the camera and its stick.")
        }
        PushButton {
            enabled: shadow.ready
            text: shadow.picking ? qsTr("Cancel") : shadow.marks > 0 ? qsTr("Mark it here too") : qsTr("Take out a shadow")
            onClicked: shadow.picking = !shadow.picking
            Layout.fillWidth: true
        }
        LabelledSlider {
            visible: shadow.marks > 0
            label: qsTr("How much of the shadow"); unit: "%"; from: 0; to: 100
            value: root.setting("shadow.strength", 1) * 100
            onMoved: v => project.setSetting("shadow.strength", Math.round(v) / 100)
            Layout.fillWidth: true
        }
        PushButton {
            visible: shadow.marks > 0
            text: qsTr("Leave the shadow in")
            onClicked: shadow.clear()
            Layout.fillWidth: true
        }
    }
}
