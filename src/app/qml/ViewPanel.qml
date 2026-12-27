import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

Rectangle {
    id: root
    required property var view
    color: Theme.panel
    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: Theme.gap
            TrackPanel { visible: player.is360; Layout.fillWidth: true; Layout.margins: Theme.gap }
            ColumnLayout {
                visible: player.is360
                Layout.fillWidth: true
                Layout.margins: Theme.gap
                spacing: Theme.gap
                ViewPresets { Layout.fillWidth: true }
                Label { text: qsTr("View"); color: Theme.text; font.bold: true }
                LabelledSlider { label: qsTr("Pan"); from: -180; to: 180; value: root.view.yaw; onMoved: v => root.view.yaw = v; Layout.fillWidth: true }
                LabelledSlider { label: qsTr("Tilt"); from: -90; to: 90; value: root.view.pitch; onMoved: v => root.view.pitch = v; Layout.fillWidth: true }
                LabelledSlider { label: qsTr("Roll"); from: -180; to: 180; value: root.view.roll; onMoved: v => root.view.roll = v; Layout.fillWidth: true }
                LabelledSlider { label: qsTr("Field of view"); from: 20; to: root.view.maxFov; value: root.view.fov; onMoved: v => root.view.fov = v; Layout.fillWidth: true }
                LabelledSlider { label: qsTr("Soften edges"); unit: "%"; from: 0; to: 100; value: Math.min(100, root.view.wide * 100); onMoved: v => root.view.wide = v / 100; Layout.fillWidth: true }
                Button { text: qsTr("Reset view"); onClicked: project.resetView(); Layout.fillWidth: true }
            }
            JoinPanel { visible: player.is360; Layout.fillWidth: true; Layout.margins: Theme.gap }
            StabilizePanel { visible: player.is360; Layout.fillWidth: true; Layout.margins: Theme.gap }
            ColumnLayout {
                visible: player.loaded
                Layout.fillWidth: true
                Layout.margins: Theme.gap
                spacing: 8
                Label { text: qsTr("Clip"); color: Theme.text; font.bold: true }
                CheckBox {
                    visible: player.hasProxy
                    text: qsTr("Play the small preview file (.LRF)")
                    checked: player.usingProxy
                    onToggled: player.usingProxy = checked
                }
                CheckBox {
                    visible: player.is360
                    text: qsTr("Swap front and back lenses")
                    checked: player.lensSwapped
                    onToggled: player.lensSwapped = checked
                }
                CheckBox { id: showDetails; text: qsTr("Show technical details") }
                TextEdit {
                    visible: showDetails.checked
                    Layout.fillWidth: true
                    readOnly: true
                    selectByMouse: true
                    wrapMode: Text.Wrap
                    color: Theme.quiet
                    text: player.details.join("\n")
                }
            }
        }
    }
}
