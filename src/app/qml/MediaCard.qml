import QtQuick
import QtQuick.Controls
import "."

// A clip, photo or piece of music in the media base: a line with a small picture, or with `tall` a picture with its name below.
Rectangle {
    id: card
    property var item: ({})  // see MediaShelf::items
    property bool tall: false
    signal chosen()
    signal findWanted(string clip)
    signal carried(var thing, real x, real y)
    signal dropped(bool put)

    readonly property bool sound: item.index < 0
    readonly property bool bad: item.kind === "broken"
    readonly property bool ready: sound ? !item.reading : item.length > 0
    readonly property string label: item.name ?? ""
    readonly property string kind: bad ? qsTr("Can't be opened") : !ready ? qsTr("Reading…") : sound ? qsTr("Music")
        : item.photo ? (item.is360 ? qsTr("360 photo") : qsTr("Photo")) : item.is360 ? "360" : qsTr("Video")
    readonly property bool busy: hover.hovered || add.visualFocus || remove.visualFocus
    // What there is room for in a wide panel.
    readonly property string more: [item.wide > 0 ? item.wide + " × " + item.high : "", item.fps > 0 && !item.photo ? qsTr("%1 fps").arg(Number(item.fps.toFixed(2))) : "",
        item.date > 0 ? new Date(item.date * 1000).toLocaleDateString(Qt.locale(), Locale.ShortFormat) : ""].filter(w => w).join(" · ")
    function lengthText(s) { return Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0") }
    readonly property string hint: bad ? item.problem ?? ""
        : (sound ? (item.used ? qsTr("%1\nClick to see it on the timeline") : qsTr("%1\nDrag it under the video, or choose the plus"))
        : item.photo ? qsTr("%1\nClick to choose its view and colours, or drag it onto the timeline") : qsTr("%1\nClick to look at it and choose a part, or drag it onto the timeline")).arg(label)
          + (more ? "\n" + more : "") + (!sound && light.ready > 0 && light.has(item.clip) ? "\n" + qsTr("Has a light copy") : "")

    radius: 6
    color: item.current ? "#2d3b52" : hover.hovered ? Theme.raised : Theme.window
    border { width: item.current ? 1 : 0; color: Theme.accent }
    Accessible.role: Accessible.ListItem
    Accessible.name: label
    HoverHandler { id: hover }
    ToolTip.text: hint
    ToolTip.visible: hover.hovered && !add.hovered && !remove.hovered && !find.hovered
    ToolTip.delay: 700
    CarryArea {
        anchors.fill: parent
        enabled: !card.bad
        thing: card.sound ? (card.item.url ? { kind: "music", file: card.item.url } : null) : card.ready ? { kind: "clip", index: card.item.index } : null
        words: card.label
        picture: card.item.picture ?? ""
        onChosen: card.chosen()
        onCarried: (thing, x, y) => card.carried(thing, x, y)
        onDropped: put => card.dropped(put)
    }
    Rectangle {
        id: picture
        x: 6; y: card.tall ? 6 : (card.height - height) / 2
        width: card.tall ? card.width - 12 : 78
        height: card.tall ? Math.round(width * 9 / 16) : 44
        radius: 3; clip: true
        color: !card.sound ? "black" : card.bad ? Theme.raised : Theme.music
        Image { anchors.fill: parent; source: card.item.picture ?? ""; fillMode: Image.PreserveAspectCrop }
        Icon { visible: card.sound; anchors.centerIn: parent; name: "music"; color: "white"; width: card.tall ? Math.min(40, picture.height * 0.55) : 24; height: width }
        Badge { visible: card.item.length > 0 && !card.item.photo; anchors { right: parent.right; bottom: parent.bottom; margins: 2 } text: card.lengthText(card.item.length ?? 0) }
        Badge { visible: card.tall && !card.sound; anchors { left: parent.left; bottom: parent.bottom; margins: 2 } text: card.kind }
        Rectangle {  // the word for it has no room there
            visible: card.tall && (card.item.used ?? false)
            anchors { right: parent.right; top: parent.top; margins: 3 }
            width: 16; height: 16; radius: 8; color: "#c0000000"
            Icon { anchors.centerIn: parent; name: "tick"; color: "white"; width: 12; height: 12 }
        }
    }
    component Badge: Rectangle {
        property alias text: words.text
        width: words.width + 6; height: words.height + 2; radius: 2; color: "#c0000000"
        Label { id: words; anchors.centerIn: parent; color: "white"; font.pixelSize: 10 }
    }
    Label {
        id: name
        x: card.tall ? 8 : picture.x + picture.width + 8
        y: card.tall ? picture.y + picture.height + 8 : 8
        width: card.tall ? card.width - 2 * x : (details.visible ? details.x : card.width) - x - 6
        text: card.label; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle
    }
    Label {
        visible: !card.tall
        x: name.x
        anchors { bottom: parent.bottom; bottomMargin: 11 }
        text: card.kind + (card.item.used ? " · " + qsTr("used") : "")
        color: card.bad ? Theme.warning : Theme.quiet; font.pixelSize: 11
    }
    Label {
        id: details
        visible: !card.tall && card.width > 420
        anchors { right: parent.right; rightMargin: 72; verticalCenter: parent.verticalCenter }
        text: card.more; color: Theme.quiet; font.pixelSize: 11
    }
    // In the corner of a line, or on the picture, where the name needs all the room below it.
    component Small: IconButton {
        id: small
        implicitHeight: card.tall ? 24 : 28; implicitWidth: implicitHeight; symbolSize: 16
        y: card.tall ? 8 : card.height - height - 3
        background: Rectangle {
            radius: 6
            color: small.down ? Theme.line : small.hovered ? Theme.raised : card.tall ? "#c0000000" : "transparent"
            border { width: small.visualFocus ? 2 : 0; color: Theme.accent }
        }
    }
    Small {
        id: add
        x: card.tall ? 8 : card.width - width - 4
        visible: !card.bad
        enabled: card.sound ? project.sectionCount > 0 : card.ready
        symbol: "add"
        tip: !card.sound ? qsTr("Put this clip at the end of the timeline") : enabled ? qsTr("Put this music under the video") : qsTr("Put a clip on the timeline first")
        onClicked: card.sound ? project.addMusic([card.item.url]) : project.addToTimeline(card.item.index)
    }
    Small {
        id: find
        x: card.tall ? 8 : card.width - width - 4
        visible: card.bad && !card.sound
        symbol: "open"; tip: qsTr("Find this clip: show where it is now")
        onClicked: card.findWanted(card.item.clip)
    }
    Small {
        id: remove
        readonly property int along: add.visible || find.visible ? width + (card.tall ? 3 : 0) : 0  // past the other one
        x: card.tall ? 8 + along : card.width - width - 4 - along
        visible: !card.item.used && (card.sound || project.mediaCount > 1)
        opacity: card.busy || card.bad ? 1 : 0
        symbol: "clear"; tip: card.sound ? qsTr("Take this music out of the project") : qsTr("Take this clip out of the project")
        onClicked: card.sound ? project.removeSound(card.item.file) : project.removeMedia(card.item.index)
    }
}
