import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Keeps the way the panels lie now under a name, and forgets those that were kept.
Popup {
    id: root
    required property var workspace
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 380
    modal: true
    focus: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 8 }
    onAboutToShow: { name.text = ""; name.forceActiveFocus() }
    function save() { if (!name.text.trim()) return; workspace.save(name.text.trim()); close() }
    contentItem: ColumnLayout {
        spacing: Theme.gap
        Label { text: qsTr("Save this layout"); color: Theme.text; font { pixelSize: 16; bold: true } }
        TextField { id: name; placeholderText: qsTr("A name, for example: Colour work"); maximumLength: 40; Accessible.name: qsTr("Name of the layout"); onAccepted: root.save(); Layout.fillWidth: true }
        Label { visible: root.workspace.own.length > 0; text: qsTr("Your layouts"); color: Theme.quiet; font.pixelSize: 12 }
        Repeater {
            model: root.workspace.own
            RowLayout {
                id: line
                required property var modelData
                Layout.fillWidth: true
                Label { text: line.modelData.name; color: Theme.text; elide: Text.ElideRight; Layout.fillWidth: true }
                IconButton { symbol: "remove"; tip: qsTr("Delete the layout “%1”").arg(line.modelData.name); onClicked: root.workspace.forget(line.modelData.name) }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8
            PushButton { text: qsTr("Close"); onClicked: root.close() }
            PushButton { text: qsTr("Save layout"); highlighted: true; enabled: name.text.trim() !== ""; onClicked: root.save() }
        }
    }
}
