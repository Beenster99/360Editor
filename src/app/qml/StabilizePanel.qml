import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

ColumnLayout {
    id: root
    readonly property bool ready: player.motion === "ready"
    spacing: 8
    Label { text: qsTr("Stabilise"); color: Theme.text; font.bold: true }
    Label {
        visible: !root.ready
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.quiet
        text: player.motion === "reading" ? qsTr("Reading the camera's movement…") : qsTr("This clip has no motion data.")
    }
    CheckBox {
        text: qsTr("Remove shake")
        enabled: root.ready && !player.lockDirection
        checked: player.steady
        onToggled: player.steady = checked
    }
    LabelledSlider {
        label: qsTr("Smoothness"); unit: "%"; from: 0; to: 100
        enabled: root.ready && player.steady && !player.lockDirection
        value: player.smoothness * 100
        onMoved: v => player.smoothness = v / 100
        Layout.fillWidth: true
    }
    CheckBox {
        text: qsTr("Keep the horizon level")
        enabled: root.ready
        checked: player.level
        onToggled: player.level = checked
    }
    CheckBox {
        text: qsTr("Keep facing one way")
        enabled: root.ready
        checked: player.lockDirection
        onToggled: player.lockDirection = checked
    }
}
