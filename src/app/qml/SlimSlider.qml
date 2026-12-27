import QtQuick
import QtQuick.Controls.Basic as Basic
import "."

Basic.Slider {
    id: root
    implicitHeight: 24
    padding: 4
    opacity: enabled ? 1 : 0.4
    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: (root.height - height) / 2
        width: 14; height: 14; radius: 7
        color: root.pressed || root.hovered ? "white" : Theme.text
        border { width: root.visualFocus ? 2 : 0; color: Theme.accent }
    }
    background: Rectangle {
        x: root.leftPadding; y: (root.height - height) / 2
        implicitWidth: 160
        width: root.availableWidth; height: 4; radius: 2
        color: Theme.line
        Rectangle { width: root.visualPosition * parent.width; height: parent.height; radius: 2; color: Theme.accent }
    }
}
