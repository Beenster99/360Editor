import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// A library: things in groups, as many beside each other as fit, with a search over all of them. `card` draws one.
ColumnLayout {
    id: root
    property var all: []        // each has a name, and a group unless there is only one
    property Component card     // with a property `entry`
    property string hint        // what to look for, in the empty search field
    property alias footer: footer.data
    spacing: 0
    readonly property string wanted: search.text.trim().toLowerCase()
    readonly property var found: all.filter(e => wanted === "" || (e.name + " " + (e.group ?? "") + " " + e.about).toLowerCase().includes(wanted))
    readonly property var groups: found.reduce((list, e) => list.includes(e.group) ? list : list.concat([e.group]), [])
    TextField {
        id: search
        Layout.fillWidth: true
        Layout.margins: 8
        placeholderText: root.hint
        Accessible.name: root.hint
        font.pixelSize: 13
        rightPadding: 30
        Keys.onEscapePressed: text = ""
        IconButton { visible: search.text !== ""; anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter } implicitWidth: 26; implicitHeight: 26; symbolSize: 14; symbol: "clear"; tip: qsTr("Clear the search"); onClicked: search.text = "" }
    }
    ScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        Column {
            id: list
            x: 8
            width: scroll.availableWidth - 20
            spacing: 6
            readonly property int columns: Math.max(2, Math.floor((width + 8) / 118))
            readonly property real cell: (width - (columns - 1) * 8) / columns
            Repeater {
                model: root.groups
                Column {
                    id: group
                    required property string modelData
                    width: list.width
                    spacing: 6
                    Label { text: group.modelData; color: Theme.text; font { pixelSize: 13; bold: true } topPadding: 4 }
                    Flow {
                        width: parent.width
                        spacing: 8
                        Repeater {
                            model: root.found.filter(e => e.group === group.modelData)
                            Loader {
                                required property var modelData
                                width: list.cell
                                sourceComponent: root.card
                                onLoaded: item.entry = modelData
                            }
                        }
                    }
                }
            }
            Label { visible: root.found.length === 0; width: parent.width; topPadding: 16; horizontalAlignment: Text.AlignHCenter; text: qsTr("Nothing has that name"); color: Theme.quiet }
        }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
    ColumnLayout { id: footer; Layout.fillWidth: true; Layout.margins: 8; spacing: 4 }
}
