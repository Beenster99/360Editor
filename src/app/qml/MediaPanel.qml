import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The clips, photos and music of the project. Choosing a clip shows it on its own; a plus button puts it on the timeline.
Item {
    id: root
    signal importWanted()
    signal highlightsWanted()
    signal findWanted(string clip)
    signal carried(var thing, real x, real y)  // something is dragged, and now at this point of the window
    signal dropped(bool put)
    signal looked()  // a clip was chosen
    readonly property var clips: project.media  // asked for once for each change, not by every card
    readonly property var sounds: project.sounds

    function lengthText(s) { return Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0") }

    Rectangle {
        anchors.fill: parent
        color: Theme.panel

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            IconButton { symbol: "add"; text: qsTr("Import"); tip: qsTr("Add clips, photos and music to choose from"); Layout.margins: 5; Layout.bottomMargin: 0; onClicked: root.importWanted() }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 8
                clip: true
                spacing: 8
                model: project.mediaCount
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: card
                    required property int index
                    readonly property var clip_: root.clips[index] ?? ({})
                    readonly property bool bad: (clip_.problem ?? "") !== ""
                    property string label: clip_.name ?? ""
                    width: list.width; height: 64
                    radius: 6
                    color: clip_.current ? "#2d3b52" : hover.hovered ? Theme.raised : Theme.window
                    border { width: clip_.current ? 1 : 0; color: Theme.accent }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: label
                    HoverHandler { id: hover }
                    ToolTip.text: bad ? clip_.problem : (clip_.photo ? qsTr("%1\nClick to choose its view and colours, or drag it onto the timeline") : qsTr("%1\nClick to look at it and choose a part, or drag it onto the timeline")).arg(label) + (light.ready > 0 && light.has(clip_.clip) ? "\n" + qsTr("Has a light copy") : "")
                    ToolTip.visible: hover.hovered && !add.hovered && !remove.hovered && !find.hovered
                    ToolTip.delay: 700
                    CarryArea {
                        anchors.fill: parent
                        enabled: !card.bad
                        thing: card.clip_.length > 0 ? { kind: "clip", index: card.index } : null
                        words: card.label
                        picture: card.clip_.picture ?? ""
                        onChosen: { project.lookAt(card.index); root.looked() }
                        onCarried: (thing, x, y) => root.carried(thing, x, y)
                        onDropped: put => root.dropped(put)
                    }
                    Rectangle {
                        id: picture
                        x: 6; anchors.verticalCenter: parent.verticalCenter
                        width: 78; height: 44; radius: 3; color: "black"; clip: true
                        Image { anchors.fill: parent; source: card.clip_.picture ?? ""; fillMode: Image.PreserveAspectCrop }
                        Rectangle {
                            visible: card.clip_.length > 0 && !card.clip_.photo
                            anchors { right: parent.right; bottom: parent.bottom; margins: 2 }
                            width: time.width + 6; height: time.height + 2; radius: 2; color: "#c0000000"
                            Label { id: time; anchors.centerIn: parent; text: root.lengthText(card.clip_.length ?? 0); color: "white"; font.pixelSize: 10 }
                        }
                    }
                    Label {
                        anchors { left: picture.right; leftMargin: 8; right: parent.right; rightMargin: 6; top: parent.top; topMargin: 8 }
                        text: card.label; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle
                    }
                    Label {
                        anchors { left: picture.right; leftMargin: 8; bottom: parent.bottom; bottomMargin: 11 }
                        text: card.bad ? qsTr("Can't be opened") : !card.clip_.length ? qsTr("Reading…") : (card.clip_.photo ? (card.clip_.is360 ? qsTr("360 photo") : qsTr("Photo")) : card.clip_.is360 ? "360" : qsTr("Video")) + (card.clip_.used ? " · " + qsTr("used") : "")
                        color: card.bad ? Theme.warning : Theme.quiet; font.pixelSize: 11
                    }
                    IconButton {
                        id: add
                        anchors { right: parent.right; rightMargin: 4; bottom: parent.bottom; bottomMargin: 3 }
                        visible: !card.bad
                        enabled: card.clip_.length > 0
                        implicitHeight: 28; implicitWidth: 28; symbolSize: 18
                        symbol: "add"; tip: qsTr("Put this clip at the end of the timeline")
                        onClicked: project.addToTimeline(card.index)
                    }
                    IconButton {
                        id: find
                        anchors { right: parent.right; rightMargin: 4; bottom: add.bottom }
                        visible: card.bad
                        implicitHeight: 28; implicitWidth: 28; symbolSize: 16
                        symbol: "open"; tip: qsTr("Find this clip: show where it is now")
                        onClicked: root.findWanted(card.clip_.clip)
                    }
                    IconButton {
                        id: remove
                        anchors { right: add.visible ? add.left : find.left; bottom: add.bottom; bottomMargin: 0 }
                        visible: !card.clip_.used && project.mediaCount > 1 && (hover.hovered || card.bad)
                        implicitHeight: 28; implicitWidth: 28; symbolSize: 16
                        symbol: "clear"; tip: qsTr("Take this clip out of the project")
                        onClicked: project.removeMedia(card.index)
                    }
                }
                footer: Column {
                    width: list.width
                    spacing: 8
                    topPadding: root.sounds.length > 0 && project.mediaCount > 0 ? 8 : 0
                    Repeater {
                        model: root.sounds.length
                        SoundCard { required property int index; sound: root.sounds[index] ?? ({}); lengthText: root.lengthText; width: list.width; onCarried: (thing, x, y) => root.carried(thing, x, y); onDropped: put => root.dropped(put) }
                    }
                    Label {
                        width: parent.width
                        topPadding: 10
                        visible: project.mediaCount + root.sounds.length < 3
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.quiet
                        font.pixelSize: 12
                        text: project.mediaCount > 0 ? qsTr("Import more clips, photos or music, or drop them here") : qsTr("Import clips, photos or music, or drop them here")
                    }
                }
            }
            PushButton { visible: project.mediaCount > 0; enabled: highlights.ready || highlights.running; text: qsTr("Find highlights…"); onClicked: root.highlightsWanted(); Layout.fillWidth: true; Layout.margins: 8 }
            ColumnLayout {
                visible: light.making
                Layout.fillWidth: true
                Layout.margins: 10
                spacing: 4
                Label {
                    text: light.waiting ? qsTr("Light copies wait") : light.left > 1 ? qsTr("Making %1 light copies").arg(light.left) : qsTr("Making a light copy")
                    color: Theme.quiet; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true
                }
                ProgressBar { Layout.fillWidth: true; value: light.progress; palette.dark: Theme.accent; Accessible.name: qsTr("Progress of the light copy") }
            }
        }
    }
}
