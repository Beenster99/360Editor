import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Blurs the picture while the view moves, as a film camera would.
ColumnLayout {
    spacing: 8
    readonly property real amount: { project.settingsVersion; return Number(project.setting("motionBlur", 0)) || 0 }
    Label { text: qsTr("Motion blur"); color: Theme.text; font.bold: true }
    LabelledSlider {
        label: qsTr("Blur while the view moves")
        unit: "%"; from: 0; to: 100
        value: parent.amount * 100
        onMoved: v => Math.round(v) > 0 ? project.setSetting("motionBlur", Math.round(v) / 100) : project.clearSettings("motionBlur")
        Layout.fillWidth: true
    }
    Label { text: qsTr("Makes quick moves look smoother. 50% looks like a film camera. A view that stands still stays sharp."); color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
}
