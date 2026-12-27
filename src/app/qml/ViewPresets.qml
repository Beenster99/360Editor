import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Ready-made views.
ColumnLayout {
    spacing: 8
    Label { text: qsTr("Ready-made views"); color: Theme.text; font.bold: true }
    GridLayout {
        columns: 2
        columnSpacing: 8; rowSpacing: 8
        Repeater {
            // In the order of e360::ViewPreset.
            model: [qsTr("Linear"), qsTr("Dewarp"), qsTr("Ultra wide"), qsTr("Tiny planet"), qsTr("Crystal ball")]
            PushButton {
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
