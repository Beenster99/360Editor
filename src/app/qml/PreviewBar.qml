import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Says that the picture is a clip on its own and not the finished video, with the two ways on from there.
Rectangle {
    color: Theme.looking
    implicitHeight: 42
    RowLayout {
        anchors { fill: parent; leftMargin: 14; rightMargin: 6 }
        spacing: 6
        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: "white"
            text: project.trimmed ? qsTr("The marked part is %1 s long").arg((project.trimEnd - project.trimStart).toFixed(1))
                                  : qsTr("Mark a part with Start here and End here, or add the whole clip")
        }
        IconButton { symbol: "add"; text: qsTr("Add to timeline"); tip: qsTr("Put this at the end of the timeline"); strong: true; enabled: player.loaded && !player.loading; onClicked: project.addToTimeline(project.media.findIndex(m => m.current)) }
        IconButton { visible: project.sectionCount > 0; symbol: "clip"; text: qsTr("Back to timeline"); tip: qsTr("Go back to the finished video"); onClicked: project.backToTimeline() }
    }
}
