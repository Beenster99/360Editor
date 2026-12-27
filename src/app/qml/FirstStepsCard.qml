import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// One thing to do next, for someone's first video. In a corner of the picture, out of the way of what it asks for.
Rectangle {
    id: root
    signal helpWanted(string page)
    readonly property var step: steps.step
    readonly property bool over: step.number === 0
    visible: steps.showing
    width: 290
    height: column.implicitHeight + 24
    radius: 8
    color: Theme.panel
    border.color: Theme.line
    MouseArea { anchors.fill: parent }  // the picture underneath should feel nothing
    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            Label { text: root.over ? qsTr("First steps") : qsTr("First steps: %1 of %2").arg(root.step.number).arg(root.step.of); color: Theme.quiet; font.pixelSize: 12; Layout.fillWidth: true }
            IconButton { symbol: "clear"; symbolSize: 14; implicitWidth: 26; implicitHeight: 26; tip: qsTr("Put the first steps away. The Help menu brings them back"); onClicked: steps.close() }
        }
        Label { text: root.step.title; color: Theme.text; font.pixelSize: 16; font.bold: true; Layout.fillWidth: true }
        Label { text: root.step.words; color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            IconButton { symbol: "help"; text: root.over ? qsTr("How do I…?") : qsTr("More about this"); tip: qsTr("Opens the help"); onClicked: root.helpWanted(root.step.help) }
            Item { Layout.fillWidth: true }
            PushButton { text: root.over ? qsTr("Done") : qsTr("Skip"); onClicked: root.over ? steps.close() : steps.skip() }
        }
    }
}
