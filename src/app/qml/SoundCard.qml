import QtQuick
import QtQuick.Controls
import "."

// A sound file in the media base. Its plus button puts it under the video; choosing it shows where it is there.
Rectangle {
    id: card
    property var sound: ({})
    property var lengthText  // makes words of seconds
    signal carried(var thing, real x, real y)  // see MediaPanel
    signal dropped(bool put)
    readonly property bool bad: (sound.problem ?? "") !== ""
    readonly property string label: sound.name ?? ""
    height: 64
    radius: 6
    color: sound.current ? "#2d3b52" : hover.hovered ? Theme.raised : Theme.window
    border { width: sound.current ? 1 : 0; color: Theme.accent }
    Accessible.role: Accessible.ListItem
    Accessible.name: label
    HoverHandler { id: hover }
    ToolTip.text: bad ? sound.problem : sound.used ? qsTr("%1\nClick to see it on the timeline").arg(label) : qsTr("%1\nDrag it under the video, or choose the plus").arg(label)
    ToolTip.visible: hover.hovered && !add.hovered && !remove.hovered
    ToolTip.delay: 700
    CarryArea {
        anchors.fill: parent
        enabled: !card.bad
        thing: card.sound.url ? { kind: "music", file: card.sound.url } : null
        words: card.label
        onChosen: project.showSound(card.sound.file)
        onCarried: (thing, x, y) => card.carried(thing, x, y)
        onDropped: put => card.dropped(put)
    }
    Rectangle {
        id: picture
        x: 6; anchors.verticalCenter: parent.verticalCenter
        width: 78; height: 44; radius: 3
        color: card.bad ? Theme.raised : Theme.music
        Icon { anchors.centerIn: parent; name: "music"; color: "white"; width: 24; height: 24 }
        Rectangle {
            visible: card.sound.length > 0
            anchors { right: parent.right; bottom: parent.bottom; margins: 2 }
            width: time.width + 6; height: time.height + 2; radius: 2; color: "#c0000000"
            Label { id: time; anchors.centerIn: parent; text: card.lengthText(card.sound.length ?? 0); color: "white"; font.pixelSize: 10 }
        }
    }
    Label {
        anchors { left: picture.right; leftMargin: 8; right: parent.right; rightMargin: 6; top: parent.top; topMargin: 8 }
        text: card.label; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle
    }
    Label {
        anchors { left: picture.right; leftMargin: 8; bottom: parent.bottom; bottomMargin: 11 }
        text: card.bad ? qsTr("Can't be opened") : card.sound.reading ? qsTr("Reading…") : qsTr("Music") + (card.sound.used ? " · " + qsTr("used") : "")
        color: card.bad ? Theme.warning : Theme.quiet; font.pixelSize: 11
    }
    IconButton {
        id: add
        anchors { right: parent.right; rightMargin: 4; bottom: parent.bottom; bottomMargin: 3 }
        visible: !card.bad
        enabled: project.sectionCount > 0
        implicitHeight: 28; implicitWidth: 28; symbolSize: 18
        symbol: "add"; tip: enabled ? qsTr("Put this music under the video") : qsTr("Put a clip on the timeline first")
        onClicked: project.addMusic([card.sound.url])
    }
    IconButton {
        id: remove
        anchors { right: add.visible ? add.left : parent.right; rightMargin: add.visible ? 0 : 4; bottom: add.bottom }
        visible: !card.sound.used && (hover.hovered || card.bad)
        implicitHeight: 28; implicitWidth: 28; symbolSize: 16
        symbol: "clear"; tip: qsTr("Take this music out of the project")
        onClicked: project.removeSound(card.sound.file)
    }
}
