import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The effects of a section. An effect is on while the project has a setting for it.
ColumnLayout {
    id: root
    spacing: 8
    // The names after "effect." are those of render/Effects.h. `usual` is how strong it starts, in percent.
    readonly property var all: [
        { id: "blur", name: qsTr("Blur"), usual: 30, about: qsTr("Makes the whole picture soft") },
        { id: "softEdges", name: qsTr("Soft edges"), usual: 50, about: qsTr("Blurs everything but the middle") },
        { id: "sharpen", name: qsTr("Sharpen"), usual: 40, about: qsTr("Brings out fine detail") },
        { id: "glow", name: qsTr("Glow"), usual: 50, about: qsTr("Bright parts shine into what is around them") },
        { id: "vignette", name: qsTr("Vignette"), usual: 50, about: qsTr("Darkens the corners") },
        { id: "grain", name: qsTr("Film grain"), usual: 30, about: qsTr("Adds the moving grain of film") },
        { id: "fringe", name: qsTr("Colour fringe"), usual: 50, about: qsTr("Splits colours towards the edges, like a cheap lens") },
        { id: "pixelate", name: qsTr("Pixelate"), usual: 40, about: qsTr("Turns the picture into blocks") }
    ]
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
