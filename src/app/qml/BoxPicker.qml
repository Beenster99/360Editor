import QtQuick
import "."

// Lies over the preview while a box has to be dragged round something in it.
MouseArea {
    id: root
    required property var view
    property point from
    signal picked(real x0, real y0, real x1, real y1)
    cursorShape: Qt.CrossCursor
    onPressed: mouse => from = Qt.point(mouse.x, mouse.y)
    onReleased: mouse => picked(from.x, from.y, mouse.x, mouse.y)
    onWheel: wheel => root.view.fov *= Math.pow(0.999, wheel.angleDelta.y)
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border { width: 2; color: Theme.accent }
    }
    Rectangle {
        visible: root.pressed
        x: Math.min(root.from.x, root.mouseX); y: Math.min(root.from.y, root.mouseY)
        width: Math.abs(root.mouseX - root.from.x); height: Math.abs(root.mouseY - root.from.y)
        color: "#304c9ffe"
        border { width: 2; color: Theme.accent }
    }
}
