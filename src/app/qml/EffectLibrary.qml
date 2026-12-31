import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Effects and colour filters, to click or to drag onto a clip. A click puts one on the section at the playhead, or takes it off.
Item {
    id: root
    required property var timeline
    signal carried(var thing, real x, real y)
    signal dropped(bool put)
    signal settingsWanted(string tab)
    property string adjusts: "effects"  // the tab of the one used last
    readonly property bool can: player.loaded && !project.inSpace
    readonly property var all: Library.effects.map(e => Object.assign({ group: qsTr("Effects"), thing: { kind: "effect", id: e.id, amount: e.usual / 100 } }, e))
        .concat(colors.filters.map(f => ({ id: f.id, name: f.name, about: qsTr("Changes the colours of the whole picture"), group: qsTr("Colour filters"), thing: { kind: "look", id: f.id } })))
    function on(e) {
        if (!can || !e.thing) return false
        if (e.thing.kind === "look") { colors.version; return colors.value("filter") === e.id }
        project.settingsVersion
        return project.setting("effect." + e.id) !== undefined
    }
    function tabOf(e) { return e.thing.kind === "look" ? "color" : "effects" }
    function use(e) {
        if (!can) return
        const was = on(e)
        adjusts = tabOf(e)
        if (e.thing.kind === "look") colors.set("filter", was ? "" : e.id)
        else if (was) project.clearSettings("effect." + e.id)
        else project.setSetting("effect." + e.id, e.thing.amount)
    }
    LibraryPanel {
        anchors.fill: parent
        all: root.all
        hint: qsTr("Search effects")
        card: LibraryCard {
            property var entry: ({})
            text: entry.name ?? ""; about: entry.about ?? ""
            on: root.on(entry)
            thing: entry.thing ?? null
            onChosen: root.use(entry)
            onCarried: (thing, x, y) => root.carried(thing, x, y)
            onDropped: put => { if (put) root.adjusts = root.tabOf(entry); root.dropped(put) }
            Image { anchors.fill: parent; fillMode: Image.PreserveAspectCrop; source: parent.parent.entry?.id ? "qrc:/library/" + parent.parent.entry.id + ".jpg" : "" }
        }
        footer: [
            Label {
                Layout.fillWidth: true
                visible: root.height > 320
                wrapMode: Text.Wrap; font.pixelSize: 12; color: Theme.quiet
                text: root.can ? qsTr("Click one for the clip at the playhead, or drag it onto any clip. Click it again to take it off.") : qsTr("Go to a clip on the timeline first.")
            },
            PushButton { text: qsTr("Adjust the strength"); enabled: root.can; onClicked: root.settingsWanted(root.adjusts); Layout.fillWidth: true }
        ]
    }
}
