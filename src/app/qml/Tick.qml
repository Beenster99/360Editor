import QtQuick
import QtQuick.Controls.Basic as Basic
import "."

// A tick box with its words.
Basic.CheckBox {
    id: root
    implicitHeight: 30
    padding: 0
    spacing: 10
    opacity: enabled ? 1 : 0.4
    indicator: Rectangle {
        y: (root.height - height) / 2
        width: 18; height: 18; radius: 4
        color: root.checked ? Theme.accent : root.hovered ? Theme.line : Theme.raised
        border { width: root.visualFocus ? 2 : root.checked ? 0 : 1; color: root.visualFocus ? "white" : Theme.quiet }
        Icon { anchors.centerIn: parent; visible: root.checked; name: "tick"; color: "#0b1a2b"; width: 18; height: 18 }
    }
    contentItem: Text {
        leftPadding: root.indicator.width + root.spacing
        text: root.text
        color: Theme.text
        font.pixelSize: 13
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
