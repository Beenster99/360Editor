import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The effects of a section. An effect is on while the project has a setting for it.
ColumnLayout {
    id: root
    spacing: 8
    readonly property var all: Library.effects
    function amount(effect) { project.settingsVersion; return project.setting("effect." + effect.id) }
    readonly property bool any: all.some(e => amount(e) !== undefined)

    // The buttons stay where they are, so that a second click never lands on something else.
    GridLayout {
        columns: 2
        columnSpacing: 8; rowSpacing: 8
        Layout.fillWidth: true
        Repeater {
            model: root.all
            PushButton {
                required property var modelData
                text: modelData.name
                highlighted: root.amount(modelData) !== undefined
                Accessible.checked: highlighted
                Accessible.description: modelData.about
                ToolTip { text: parent.modelData.about; visible: parent.hovered; delay: 500 }
                onClicked: highlighted ? project.clearSettings("effect." + modelData.id) : project.setSetting("effect." + modelData.id, modelData.usual / 100)
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
        }
    }
    Label { text: root.any ? qsTr("Strength") : qsTr("Click an effect to add it to this clip. Click it again to take it off."); color: root.any ? Theme.text : Theme.quiet; font.bold: root.any; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.topMargin: 6 }
    Repeater {
        model: root.all
        LabelledSlider {
            required property var modelData
            readonly property var amount: root.amount(modelData)
            visible: amount !== undefined
            label: modelData.name
            unit: "%"; from: 0; to: 100
            value: (Number(amount) || 0) * 100
            onMoved: v => project.setSetting("effect." + modelData.id, Math.round(v) / 100)
            Layout.fillWidth: true
        }
    }
    PushButton { visible: root.any; text: qsTr("Remove all effects"); onClicked: project.clearSettings("effect."); Layout.fillWidth: true; Layout.topMargin: 6 }
}
