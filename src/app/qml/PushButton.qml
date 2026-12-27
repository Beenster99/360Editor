import QtQuick
import QtQuick.Controls.Basic as Basic
import "."

Basic.Button {
    id: root
    implicitHeight: 34
    leftPadding: 14; rightPadding: 14
    opacity: enabled ? 1 : 0.4
    contentItem: Text {
        text: root.text
        color: root.highlighted ? "#0b1a2b" : Theme.text
        font { pixelSize: 13; bold: root.highlighted }
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 6
        color: root.highlighted ? (root.hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent)
             : root.down || root.hovered ? Theme.line : Theme.raised
        border { width: root.visualFocus ? 2 : 0; color: Theme.accent }
    }
}
