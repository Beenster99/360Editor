import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Moves the picture for one shape only, so that a wide and a tall video can come from one edit.
ColumnLayout {
    id: root
    spacing: 8
    readonly property string prefix: "frame." + project.shape + "."
    function read(name, fallback) { project.settingsVersion; return Number(project.setting(prefix + name, fallback)) }
    function write(name, v) { project.setSetting(prefix + name, v) }
    readonly property bool fill: { project.settingsVersion; return project.setting(prefix + "fill", false) === true }
    readonly property bool set: read("pan", 0) !== 0 || read("tilt", 0) !== 0 || read("zoom", 1) !== 1 || fill

    Label { text: qsTr("Framing for %1 only").arg(project.shape); color: Theme.text; font.bold: true }
    Label { text: qsTr("Adjusts this shape and leaves the others alone. Change the shape under the picture."); color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
    Tick { visible: !player.is360; text: qsTr("Fill the picture, without bars"); checked: root.fill; onToggled: { root.write("fill", checked); checked = Qt.binding(() => root.fill) } }
    LabelledSlider { visible: player.is360; label: qsTr("Move sideways"); from: -90; to: 90; value: root.read("pan", 0); onMoved: v => root.write("pan", Math.round(v)); Layout.fillWidth: true }
    LabelledSlider { visible: player.is360; label: qsTr("Move up or down"); from: -60; to: 60; value: root.read("tilt", 0); onMoved: v => root.write("tilt", Math.round(v)); Layout.fillWidth: true }
    LabelledSlider {
        label: qsTr("Closer or wider"); unit: "%"; from: player.is360 ? 50 : 100; to: 300
        value: root.read("zoom", 1) * 100
        onMoved: v => root.write("zoom", Math.abs(v - 100) < 4 ? 1 : Math.round(v) / 100)
        Layout.fillWidth: true
    }
    readonly property bool cut: !player.is360 && (fill || read("zoom", 1) > 1)  // something is outside the picture
    LabelledSlider { visible: root.cut; label: qsTr("Left or right part"); unit: "%"; from: -100; to: 100; value: root.read("x", 0) * 100; onMoved: v => root.write("x", Math.round(v) / 100); Layout.fillWidth: true }
    LabelledSlider { visible: root.cut; label: qsTr("Lower or upper part"); unit: "%"; from: -100; to: 100; value: root.read("y", 0) * 100; onMoved: v => root.write("y", Math.round(v) / 100); Layout.fillWidth: true }
    PushButton { visible: project.sectionCount > 1 && !project.previewing; text: qsTr("Same framing for all sections"); onClicked: project.settingsEverywhere(root.prefix); Layout.fillWidth: true }
    PushButton { visible: root.set; text: qsTr("Remove this framing"); onClicked: project.clearSettings(root.prefix); Layout.fillWidth: true }
}
