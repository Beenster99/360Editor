import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Ready-made views and the shape of the finished picture.
ColumnLayout {
    spacing: 8
    Label { text: qsTr("Picture shape"); color: Theme.text; font.bold: true }
    RowLayout {
        spacing: 8
        Repeater {
            model: ["16:9", "9:16", "1:1"]
            Button {
                required property string modelData
                text: modelData
                highlighted: project.shape === modelData
                palette.dark: Theme.accent  // Basic style fills highlighted buttons with this
                palette.brightText: "white"
                onClicked: project.shape = modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
        }
    }
    Label { text: qsTr("Ready-made views"); color: Theme.text; font.bold: true; Layout.topMargin: 8 }
    GridLayout {
        columns: 2
        columnSpacing: 8; rowSpacing: 8
        Repeater {
            // In the order of e360::ViewPreset.
            model: [qsTr("Linear"), qsTr("Dewarp"), qsTr("Ultra wide"), qsTr("Tiny planet"), qsTr("Crystal ball")]
            Button {
                required property string modelData
                required property int index
                text: modelData
                onClicked: project.applyPreset(index)
                Layout.columnSpan: index === 4 ? 2 : 1  // the odd one out fills its row
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
        }
    }
}
