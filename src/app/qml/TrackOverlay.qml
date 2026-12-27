import QtQuick
import "."

// Lies over the preview while a subject is being picked or followed.
Item {
    id: root
    required property var view
    visible: tracker.picking || tracker.running
    MouseArea { anchors.fill: parent }  // nothing moves the view meanwhile
    BoxPicker {
        visible: tracker.picking
        anchors.fill: parent
        view: root.view
        onPicked: (x0, y0, x1, y1) => tracker.pick(x0, y0, x1, y1)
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
