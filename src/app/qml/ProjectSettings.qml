import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// What the finished video should be. Used for a new project, and to change the one that is open.
// Nothing happens until the last button is chosen.
Dialog {
    id: root
    signal helpWanted()
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }
    property bool fresh: false  // for a new project
    property string shape: "16:9"
    property int lines: 2160
    property real fps: 0

    function openNew() { fresh = true; shape = appSettings.shape; lines = appSettings.lines; fps = appSettings.fps; open() }
    function openCurrent() { fresh = false; shape = project.shape; lines = project.lines; fps = project.fps; open() }

    readonly property var shapes: ["16:9", "9:16", "1:1"]
    readonly property var names: ["4K", "1440p", "1080p"]  // as exporter.sizeLines
    function sizeText(side, name) {
        const other = side * 16 / 9
        const size = shape === "16:9" ? [other, side] : shape === "9:16" ? [side, other] : [side, side]
        return qsTr("%1 (%2 × %3)").arg(name).arg(size[0]).arg(size[1])
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 460
    modal: true
    focus: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }

    component Choice: ComboBox {
        Layout.fillWidth: true
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
    }
    component Name: Label { color: Theme.quiet }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        Label {
            text: root.fresh ? qsTr("New project") : qsTr("Project settings")
            color: Theme.text
            font.pixelSize: 18
            font.bold: true
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: 8
            Name { text: qsTr("Picture shape") }
            Choice {
                property string label: qsTr("Shape of the project")
                Accessible.name: label
                model: [qsTr("16:9 wide"), qsTr("9:16 phone"), qsTr("1:1 square")]
                currentIndex: root.shapes.indexOf(root.shape)
                onActivated: i => root.shape = root.shapes[i]
            }
            Name { text: qsTr("Frame size") }
            Choice {
                property string label: qsTr("Frame size of the project")
                Accessible.name: label
                model: root.names.map((name, i) => root.sizeText(exporter.sizeLines[i], name))
                currentIndex: exporter.sizeLines.indexOf(root.lines)
                onActivated: i => root.lines = exporter.sizeLines[i]
            }
            Name { text: qsTr("Frame rate") }
            Choice {
                property string label: qsTr("Frame rate of the project")
                Accessible.name: label
                model: exporter.rates
                currentIndex: exporter.rateValues.findIndex(v => Math.abs(v - root.fps) < 0.001)
                onActivated: i => root.fps = exporter.rateValues[i]
            }
            Name { visible: !root.fresh; text: qsTr("Saved as") }
            Label {
                visible: !root.fresh
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                color: Theme.text
                text: project.file || qsTr("Not saved yet")
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.quiet
            text: root.fresh ? qsTr("You can change these later, in the File menu.")
                             : qsTr("Exports start from these. You can still choose others for one export.")
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            PushButton { text: qsTr("Cancel"); onClicked: root.close() }
            PushButton {
                text: root.fresh ? qsTr("Create project") : qsTr("Use these settings")
                highlighted: true
                onClicked: {
                    if (root.fresh) project.create(root.shape, root.lines, root.fps)
                    else project.setOutput(root.shape, root.lines, root.fps)
                    root.close()
                }
            }
        }
    }
}
