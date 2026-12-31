import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Says that the picture is a clip on its own and not the finished video, with the two ways on from there.
Rectangle {
    id: root
    signal photosWanted()
    color: Theme.looking
    implicitHeight: 42
    RowLayout {
        anchors { fill: parent; leftMargin: 14; rightMargin: 6 }
        spacing: 6
        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: "white"
            text: player.photo ? (player.is360 ? qsTr("Turn the picture to the view you want to keep") : qsTr("An ordinary photo. You can change its colours and add effects"))
                : project.trimmed ? qsTr("The marked part is %1 s long").arg((project.trimEnd - project.trimStart).toFixed(1))
                                  : qsTr("Mark a part with Start here and End here, or add the whole clip to the timeline")
        }
        IconButton {
            visible: player.photo && project.photoCount > 1
            symbol: "same"; text: qsTr("Same for all"); tip: qsTr("Give the other photos the view or the look of this one")
            onClicked: alike.popup(this, 0, height)
            Menu {
                id: alike
                implicitWidth: 300
                MenuItem { text: qsTr("Use this view for all photos"); enabled: player.is360; onTriggered: project.photosLikeThis(true, false) }
                MenuItem { text: qsTr("Use these colours and effects for all"); onTriggered: project.photosLikeThis(false, true) }
                MenuItem { text: qsTr("Use both for all photos"); enabled: player.is360; onTriggered: project.photosLikeThis(true, true) }
            }
        }
        IconButton { visible: player.photo; symbol: "export"; text: qsTr("Export photos"); tip: qsTr("Save this photo, or all of them"); strong: true; onClicked: root.photosWanted() }
        IconButton { symbol: "add"; text: qsTr("Add to timeline"); tip: qsTr("Put this at the end of the timeline"); strong: !player.photo; enabled: player.loaded && !player.loading; onClicked: project.addToTimeline(project.media.findIndex(m => m.current)) }
        IconButton { visible: project.sectionCount > 0; symbol: "clip"; text: qsTr("Back to timeline"); tip: qsTr("Go back to the finished video"); onClicked: project.backToTimeline() }
    }
}
