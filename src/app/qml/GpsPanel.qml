import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// The rides of the project, how the clip at the playhead is lined up with them, and how the gauges look.
ColumnLayout {
    id: root
    signal filesWanted()
    spacing: 8
    readonly property bool any: gps.files.some(f => !f.problem)
    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Choice: PushButton { property bool chosen; highlighted: chosen; Accessible.checked: chosen; leftPadding: 4; rightPadding: 4; Layout.fillWidth: true; Layout.preferredWidth: 1 }

    Quiet { visible: gps.files.length === 0; text: qsTr("Shows your speed, route and elevation over the video, from the recording of a ride: a .gpx, .fit or .tcx file from a satnav, watch or phone app.") }
    Repeater {
        model: gps.files.length
        RowLayout {
            id: row
            required property int index
            readonly property var file: gps.files[index] ?? ({ name: "", about: "", problem: "" })
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 2
                Layout.fillWidth: true
                Label { text: row.file.name; color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                Label { text: row.file.problem || row.file.about; color: row.file.problem ? Theme.warning : Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
            IconButton { symbol: "clear"; implicitHeight: 28; tip: qsTr("Remove %1").arg(row.file.name); onClicked: gps.remove(row.index) }
        }
    }
    PushButton { text: gps.files.length ? qsTr("Add another ride…") : qsTr("Add a ride…"); highlighted: gps.files.length === 0; onClicked: root.filesWanted(); Layout.fillWidth: true }

    ColumnLayout {
        visible: root.any
        spacing: 8
        Layout.fillWidth: true
        Heading { text: qsTr("This clip and the ride") }
        Label { text: gps.moment; visible: text; color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Label { text: gps.about; color: gps.fits ? Theme.quiet : Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            IconButton { symbol: "previous"; tip: qsTr("The time before that you set off"); onClicked: gps.setOffHere(-1) }
            Choice { text: qsTr("I set off here"); onClicked: gps.setOffHere(0) }
            IconButton { symbol: "next"; tip: qsTr("The next time that you set off"); onClicked: gps.setOffHere(1) }
        }
        Quiet { text: qsTr("Put the playhead where you start to move, then click. The arrows try your other stops."); font.pixelSize: 12 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: [[-3600, qsTr("−1 h")], [-60, qsTr("−1 min")], [-1, qsTr("−1 s")], [1, qsTr("+1 s")], [60, qsTr("+1 min")], [3600, qsTr("+1 h")]]
                Choice { required property var modelData; text: modelData[1]; onClicked: gps.shift(modelData[0]); Layout.preferredWidth: implicitWidth }
            }
        }
        PushButton { visible: gps.lined; text: qsTr("Go by the clip's clock again"); onClicked: gps.automatic(); Layout.fillWidth: true }
        PushButton { visible: gps.lined && gps.others; text: qsTr("Correct all other clips the same way"); onClicked: gps.useForOthers(); Layout.fillWidth: true }
        Tick { text: qsTr("Show in this section"); checked: !gps.hidden; onToggled: gps.setHidden(!checked); Layout.fillWidth: true }

        Heading { text: qsTr("What to show") }
        Repeater {
            model: [qsTr("Speed"), qsTr("Route"), qsTr("Elevation")]
            ColumnLayout {
                id: one
                required property int index
                required property string modelData
                readonly property var gauge: gps.gauges[index]
                spacing: 2
                Layout.fillWidth: true
                Tick { text: one.modelData; checked: one.gauge.on; onToggled: gps.setGauge(one.index, { on: checked }); Layout.fillWidth: true }
                LabelledSlider { visible: one.gauge.on; label: qsTr("%1 size").arg(one.modelData); unit: "%"; from: 6; to: 60; value: one.gauge.size; onMoved: v => gps.setGauge(one.index, { size: Math.round(v) }); Layout.fillWidth: true }
            }
        }
        Quiet { text: qsTr("Drag them into place in the picture."); font.pixelSize: 12 }

        Heading { text: qsTr("Looks") }
        RowLayout {
            Layout.fillWidth: true
            Choice { text: qsTr("km/h, metres"); chosen: !gps.miles; onClicked: gps.set({ miles: false }) }
            Choice { text: qsTr("mph, feet"); chosen: gps.miles; onClicked: gps.set({ miles: true }) }
        }
        RowLayout {
            Layout.fillWidth: true
            Choice { text: qsTr("Number"); chosen: !gps.dial; onClicked: gps.set({ dial: false }) }
            Choice { text: qsTr("Dial"); chosen: gps.dial; onClicked: gps.set({ dial: true }) }
        }
        RowLayout {
            Layout.fillWidth: true
            Choice { text: qsTr("Whole ride"); chosen: !gps.nearby; onClicked: gps.set({ nearby: false }) }
            Choice { text: qsTr("Close by"); chosen: gps.nearby; onClicked: gps.set({ nearby: true }) }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 7
            Repeater {
                model: [["#ffb02e", qsTr("Amber")], ["#ff5a4f", qsTr("Red")], ["#6cc3ff", qsTr("Blue")], ["#8fe08a", qsTr("Green")], ["#e58cff", qsTr("Purple")]]
                AbstractButton {
                    required property var modelData
                    implicitWidth: 28; implicitHeight: 28
                    checked: Qt.colorEqual(gps.color, modelData[0])
                    Accessible.name: modelData[1]
                    onClicked: gps.set({ color: modelData[0] })
                    background: Rectangle { radius: 14; color: parent.modelData[0]; border { width: parent.checked ? 3 : 1; color: parent.checked ? "white" : Theme.quiet } }
                }
            }
            PushButton { text: qsTr("Other…"); onClicked: { picker.selectedColor = gps.color; picker.open() } Layout.fillWidth: true }
        }
        ColorDialog { id: picker; title: qsTr("Colour of the ride"); onAccepted: gps.set({ color: selectedColor }) }
        Tick { text: qsTr("Dark box behind"); checked: gps.box; onToggled: gps.set({ box: checked }); Layout.fillWidth: true }
    }
}
