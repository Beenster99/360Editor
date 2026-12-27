import QtQuick
import "."

// Lies over the preview while a subject is being picked or followed.
Item {
    id: root
    required property var view
    visible: tracker.picking || tracker.running
    MouseArea {
        id: area
        anchors.fill: parent
        cursorShape: tracker.picking ? Qt.CrossCursor : Qt.ArrowCursor
        property point from
        onPressed: mouse => from = Qt.point(mouse.x, mouse.y)
        onReleased: mouse => tracker.pick(from.x, from.y, mouse.x, mouse.y)
        onWheel: wheel => { if (tracker.picking) root.view.fov *= Math.pow(0.999, wheel.angleDelta.y) }
    }
    Rectangle {
        visible: tracker.picking
        anchors.fill: parent
        color: "transparent"
        border { width: 2; color: Theme.accent }
    }
    Rectangle {
        visible: tracker.picking && area.pressed
        x: Math.min(area.from.x, area.mouseX); y: Math.min(area.from.y, area.mouseY)
        width: Math.abs(area.mouseX - area.from.x); height: Math.abs(area.mouseY - area.from.y)
        color: "#304c9ffe"
        border { width: 2; color: Theme.accent }
    }
    // The view keeps the subject in the middle while tracking runs, so the marker stays there.
    Rectangle {
        visible: tracker.running && tracker.subjectHeight > 0
        anchors.centerIn: parent
        width: Math.max(24, tracker.subjectHeight * root.height * 1.15); height: width
        radius: 6
        color: "transparent"
        border { width: 3; color: tracker.hidden ? Theme.warning : Theme.accent }
    }
}
