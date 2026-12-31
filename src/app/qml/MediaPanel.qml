import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The clips, photos and music of the project, from `shelf`: searched, narrowed down, sorted, and as a list or as pictures.
// Choosing a clip shows it on its own; a plus button puts it on the timeline.
// Folds to a strip. In a narrow window it opens over the picture instead of beside it.
Item {
    id: root
    signal importWanted()
    signal highlightsWanted()
    signal findWanted(string clip)
    signal carried(var thing, real x, real y)  // something is dragged, and now at this point of the window
    signal dropped(bool put)
    property bool roomy: true
    readonly property var items: shelf.items  // asked for once for each change, not by every card
    property bool open: roomy
    onRoomyChanged: open = roomy
    readonly property int full: 224
    implicitWidth: open && roomy ? full : 44
    z: 2
    function choose(item) {
        root.forceActiveFocus()  // or the next key would go to the search
        if (item.index < 0) { project.showSound(item.file); return }
        project.lookAt(item.index)
        if (!roomy) open = false
    }

    Rectangle {
        width: root.open ? root.full : parent.width
        height: parent.height
        color: Theme.panel
        MouseArea { anchors.fill: parent }  // nothing underneath should feel a click

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 5
                spacing: 2
                Label { visible: root.open; text: qsTr("Media base"); color: Theme.text; font.bold: true; Layout.leftMargin: 8; Layout.fillWidth: true }
                IconButton { visible: root.open; symbol: "add"; text: qsTr("Import"); tip: qsTr("Add clips, photos and music to choose from"); onClicked: root.importWanted() }
                IconButton { symbol: root.open ? "previous" : "next"; tip: root.open ? qsTr("Fold the media base away") : qsTr("Show the media base"); onClicked: root.open = !root.open }
            }
            IconButton { visible: !root.open; symbol: "add"; tip: qsTr("Add clips, photos and music to choose from"); Layout.leftMargin: 5; onClicked: root.importWanted() }
            Rectangle { visible: root.open; Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            RowLayout {
                visible: root.open && shelf.total > 0
                Layout.fillWidth: true
                Layout.margins: 8
                Layout.bottomMargin: 0
                spacing: 0
                TextField {
                    id: search
                    property string label: qsTr("Search the media base")
                    Accessible.name: label
                    placeholderText: qsTr("Search")
                    text: shelf.search
                    color: Theme.text
                    font.pixelSize: 13
                    leftPadding: 8; rightPadding: text ? 28 : 6
                    Layout.fillWidth: true
                    Layout.minimumWidth: 60
                    Layout.preferredHeight: 32
                    Layout.rightMargin: 4
                    background: Rectangle { color: Theme.window; radius: 6; border { width: search.activeFocus ? 2 : 1; color: search.activeFocus ? Theme.accent : Theme.line } }
                    onTextEdited: shelf.search = text
                    onAccepted: root.forceActiveFocus()
                    Keys.onEscapePressed: { shelf.search = ""; root.forceActiveFocus() }
                    IconButton { visible: search.text; anchors { right: parent.right; rightMargin: 1; verticalCenter: parent.verticalCenter } implicitHeight: 28; implicitWidth: 26; symbolSize: 14; symbol: "clear"; tip: qsTr("Clear the search"); onClicked: shelf.search = "" }
                }
                IconButton { symbol: "filter"; checked: shelf.only !== "all"; tip: qsTr("Choose what to show"); onClicked: filters.popup(this, 0, height) }
                IconButton { symbol: "sort"; tip: qsTr("Sort"); onClicked: orders.popup(this, 0, height) }
                IconButton { symbol: shelf.look === "list" ? "list" : "grid"; tip: qsTr("List or pictures"); onClicked: looks.popup(this, 0, height) }
                component Choice: MenuItem { property bool on; checkable: true; checked: on; onToggled: checked = Qt.binding(() => on) }
                component Only: Choice { property string what; on: shelf.only === what; onTriggered: shelf.only = what }
                component Order: Choice { property string what; on: shelf.order === what; onTriggered: shelf.order = what }
                component Look: Choice { property string what; on: shelf.look === what; onTriggered: shelf.look = what }
                Menu {
                    id: filters
                    Only { text: qsTr("Everything"); what: "all" }
                    MenuSeparator {}
                    Only { text: qsTr("360 video"); what: "sphere" }
                    Only { text: qsTr("Ordinary video"); what: "video" }
                    Only { text: qsTr("Photos"); what: "photo" }
                    Only { text: qsTr("Music and sound"); what: "sound" }
                    MenuSeparator {}
                    Only { text: qsTr("Not used yet"); what: "unused" }
                    Only { text: qsTr("Can't be opened"); what: "broken" }
                }
                Menu {
                    id: orders
                    Order { text: qsTr("As imported"); what: "added" }
                    Order { text: qsTr("Name"); what: "name" }
                    Order { text: qsTr("Kind"); what: "kind" }
                    Order { text: qsTr("Length"); what: "length" }
                    Order { text: qsTr("Date"); what: "date" }
                    MenuSeparator {}
                    Choice { text: qsTr("The other way round"); on: shelf.backwards; onTriggered: shelf.backwards = !shelf.backwards }
                }
                Menu {
                    id: looks
                    Look { text: qsTr("List"); what: "list" }
                    Look { text: qsTr("Small pictures"); what: "small" }
                    Look { text: qsTr("Large pictures"); what: "large" }
                }
            }
            RowLayout {
                visible: root.open && shelf.narrowed && shelf.total > 0
                Layout.fillWidth: true
                Layout.leftMargin: 10; Layout.rightMargin: 8; Layout.topMargin: 4
                Label { text: qsTr("%1 of %2").arg(shelf.count).arg(shelf.total); color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                IconButton { text: qsTr("Show all"); implicitHeight: 28; tip: qsTr("Clear the search and show everything"); onClicked: shelf.showAll() }
            }
            GridView {
                id: list
                readonly property bool tall: shelf.look !== "list"
                readonly property int columns: tall ? Math.max(1, Math.floor(width / (shelf.look === "small" ? 104 : 200))) : 1
                visible: root.open
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 8
                Layout.rightMargin: 0  // each card keeps that distance itself
                clip: true
                cellWidth: Math.floor(width / columns)
                cellHeight: tall ? Math.round((cellWidth - 20) * 9 / 16) + 40 : 72
                model: shelf.count
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: MediaCard {
                    required property int index
                    item: root.items[index] ?? ({})
                    tall: list.tall
                    width: list.cellWidth - 8; height: list.cellHeight - 8
                    onChosen: root.choose(item)
                    onFindWanted: clip => root.findWanted(clip)
                    onCarried: (thing, x, y) => root.carried(thing, x, y)
                    onDropped: put => root.dropped(put)
                }
                footer: Label {
                    readonly property bool none: shelf.count === 0 && shelf.total > 0
                    width: list.width - 8
                    topPadding: 10
                    visible: none || shelf.total < 3
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.quiet
                    font.pixelSize: 12
                    text: !visible ? "" : none ? qsTr("Nothing here fits") : shelf.total > 0 ? qsTr("Import more clips, photos or music, or drop them here") : qsTr("Import clips, photos or music, or drop them here")
                }
            }
            PushButton { visible: root.open && project.mediaCount > 0; enabled: highlights.ready || highlights.running; text: qsTr("Find highlights…"); onClicked: root.highlightsWanted(); Layout.fillWidth: true; Layout.margins: 8 }
            Item { visible: !root.open; Layout.fillHeight: true }
            ColumnLayout {
                visible: root.open && light.making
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
    Rectangle { x: root.open ? root.full - 1 : parent.width - 1; width: 1; height: parent.height; color: Theme.window }
}
