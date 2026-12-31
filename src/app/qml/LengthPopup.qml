import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// How long something on the timeline lasts, as a number.
Popup {
    id: root
    property string what
    property int index: -1
    property bool plain: true  // nothing that could play at another speed
    readonly property bool bySpeed: !plain && speeding.checked
    readonly property real wanted: read(field.text)
    property real most: 0

    function show(what, index, plain) {
        root.what = what
        root.index = index
        root.plain = plain
        most = project.longest(what, index)
        speeding.checked = false
        field.text = write(project.lengthOfThing(what, index))
        open()
    }
    function write(seconds) {
        const s = Math.round(seconds * 100) / 100
        return s < 60 ? String(s) : Math.floor(s / 60) + ":" + (s % 60 < 10 ? "0" : "") + String(Math.round(s % 60 * 100) / 100)
    }
    // Seconds, or minutes and seconds with a colon. NaN for anything else.
    function read(text) {
        const parts = text.trim().replace(",", ".").split(":")
        if (parts.length > 3 || parts.some(p => !/^\d*\.?\d+$|^\d+\.$/.test(p))) return NaN
        return parts.reduce((sum, p) => sum * 60 + Number(p), 0)
    }
    function change() {
        if (!(wanted > 0)) return
        const seconds = wanted, speed = bySpeed
        close()
        project.setLength(what, index, seconds, speed)
    }
    onOpened: { field.selectAll(); field.forceActiveFocus() }

    focus: true
    padding: 14
    width: 290
    margins: 8
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 8 }
    contentItem: ColumnLayout {
        spacing: 8
        Label { text: qsTr("Change the length"); color: Theme.text; font.bold: true }
        RowLayout {
            spacing: 8
            TextField {
                id: field
                property string label: qsTr("New length")
                Accessible.name: label
                color: Theme.text
                background: Rectangle { color: Theme.window; radius: 6; border { width: field.activeFocus ? 2 : 1; color: field.activeFocus ? Theme.accent : Theme.line } }
                onAccepted: root.change()
                Layout.fillWidth: true
            }
            Label { text: qsTr("seconds, or 1:30"); color: Theme.quiet; font.pixelSize: 12 }
        }
        Tick { id: speeding; visible: !root.plain; text: qsTr("Keep all of it and change its speed"); Layout.fillWidth: true }
        Label {
            visible: text !== ""
            text: root.bySpeed ? "" : root.wanted > root.most + 0.01 ? qsTr("There is only %1 s from where it begins, so it will last that long.").arg(root.most.toFixed(1))
                : root.plain ? "" : qsTr("Its end moves. What comes after moves along.")
            color: root.wanted > root.most + 0.01 ? Theme.warning : Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true
        }
        RowLayout {
            Item { Layout.fillWidth: true }
            PushButton { text: qsTr("Cancel"); onClicked: root.close() }
            PushButton { text: qsTr("Change"); highlighted: true; enabled: root.wanted > 0; onClicked: root.change() }
        }
    }
}
