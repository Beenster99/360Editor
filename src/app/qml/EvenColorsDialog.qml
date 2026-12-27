import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Makes the clips of a project look alike: choose the one the others follow, then see and adjust what each became.
Dialog {
    id: root
    signal helpWanted()
    readonly property var clips: visible ? colors.clips : []  // not worked out for nothing
    readonly property var lead: clips[colors.reference] ?? ({})
    readonly property bool anyMatched: clips.some(c => c.matchedTo === root.lead.name)

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 40, 640)
    height: Math.min(parent.height - 40, implicitHeight)
    modal: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        Label { text: qsTr("Even out colour across clips"); color: Theme.text; font { pixelSize: 17; bold: true } }
        Label {
            text: qsTr("Click the clip whose colours you like best. The others are made to look like it.")
            color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: contentHeight
            clip: true
            spacing: 6
            model: colors.clipCount
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { id: bar }
            delegate: Rectangle {
                id: card
                required property int index
                readonly property var clip_: root.clips[index] ?? ({})
                readonly property bool leads: index === colors.reference
                property string label: clip_.name ?? ""
                width: list.width - (bar.visible && bar.size < 1 ? 12 : 0); height: 92
                radius: 6
                color: leads ? "#2d3b52" : hover.hovered ? Theme.raised : Theme.window
                border { width: leads ? 1 : 0; color: Theme.accent }
                Accessible.role: Accessible.RadioButton
                Accessible.name: label
                Accessible.checked: leads
                HoverHandler { id: hover }
                MouseArea { anchors.fill: parent; enabled: !colors.evening; cursorShape: Qt.PointingHandCursor; onClicked: colors.reference = card.index }
                RowLayout {
                    anchors { fill: parent; margins: 8 }
                    spacing: 12
                    Rectangle {
                        implicitWidth: 135; implicitHeight: 76; radius: 3; color: "black"; clip: true
                        Image { anchors.fill: parent; source: card.clip_.picture ?? ""; fillMode: Image.PreserveAspectFit }
                    }
                    ColumnLayout {
                        spacing: 4
                        Label { text: card.label; color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                        Label {
                            visible: text !== ""
                            text: (card.clip_.problem ?? "") !== "" ? card.clip_.problem
                                : card.leads ? qsTr("The others follow this one")
                                : (card.clip_.matchedTo ?? "") === "" ? qsTr("Not matched yet")
                                : card.clip_.matchedTo === root.lead.name ? "" : qsTr("Matched to %1").arg(card.clip_.matchedTo)
                            color: (card.clip_.problem ?? "") !== "" ? Theme.warning : card.leads ? Theme.accent : Theme.quiet
                            font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true
                        }
                        LabelledSlider {
                            visible: !card.leads && (card.clip_.matchedTo ?? "") !== ""
                            enabled: !colors.evening
                            label: qsTr("Strength"); unit: "%"; from: 0; to: 100
                            value: (card.clip_.strength ?? 1) * 100
                            onMoved: v => colors.setStrength(card.index, Math.round(v) / 100)
                            Layout.fillWidth: true
                        }
                    }
                    IconButton {
                        visible: !card.leads && (card.clip_.matchedTo ?? "") !== ""
                        enabled: !colors.evening
                        symbol: "clear"; symbolSize: 16
                        tip: qsTr("Back to this clip's own colours")
                        onClicked: colors.removeMatch(card.index)
                    }
                }
            }
        }
        Tick {
            id: grade
            visible: colors.referenceGraded
            checked: true
            text: qsTr("Also give them its filter, LUT and adjustments")
        }
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            PushButton { visible: root.anyMatched && !colors.evening; text: qsTr("Remove all matches"); onClicked: colors.removeAllMatches() }
            Label { visible: colors.evening; text: qsTr("Looking at clip %1 of %2…").arg(Math.min(colors.evened + 1, colors.clipCount)).arg(colors.clipCount); color: Theme.quiet }
            Item { Layout.fillWidth: true }
            PushButton { visible: colors.evening; text: qsTr("Stop"); onClicked: colors.stopEvening() }
            PushButton { visible: !colors.evening; text: qsTr("Close"); onClicked: root.close() }
            PushButton {
                visible: !colors.evening
                highlighted: true
                text: root.anyMatched ? qsTr("Match again") : qsTr("Match all clips")
                onClicked: colors.evenOut(grade.visible && grade.checked)
            }
        }
    }
}
