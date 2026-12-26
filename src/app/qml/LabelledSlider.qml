import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

ColumnLayout {
    id: root
    property string label
    property string unit: "°"
    property real value
    property alias from: slider.from
    property alias to: slider.to
    property int decimals: 0
    signal moved(real value)
    spacing: 2
    RowLayout {
        Label { text: root.label; color: Theme.quiet; Layout.fillWidth: true }
        Label { text: root.value.toFixed(root.decimals) + root.unit; color: Theme.text }
    }
    Slider {
        id: slider
        Layout.fillWidth: true
        value: root.value
        palette.dark: Theme.accent
        palette.midlight: Theme.line
        palette.window: Theme.text
        palette.light: "white"
        Accessible.name: root.label
        onMoved: { const v = value; root.moved(v); value = Qt.binding(() => root.value) }
    }
}
