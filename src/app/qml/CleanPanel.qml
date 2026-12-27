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
}
