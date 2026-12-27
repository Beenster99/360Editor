import QtQuick
import QtQuick.Controls.Basic as Basic
import "."

// A flat button with an icon, a label or both. What it does is always in its label or its tooltip.
Basic.AbstractButton {
    id: root
    property string symbol
    property string tip
    property bool strong  // filled, for the main thing to do
    property bool stacked // icon above the label
    property int symbolSize: 20
    readonly property color ink: strong ? "#0b1a2b" : checked ? Theme.accent : Theme.text
    implicitHeight: stacked ? 52 : 34
    implicitWidth: Math.max(34, row.implicitWidth + (text ? 20 : 14))
    opacity: enabled ? 1 : 0.35
    Accessible.name: text || tip
    Accessible.description: tip
    Basic.ToolTip.text: tip
    Basic.ToolTip.visible: hovered && tip !== ""
    Basic.ToolTip.delay: 500
    background: Rectangle {
        radius: 6
        color: root.strong ? (root.hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent)
             : root.down ? Theme.line : root.hovered ? Theme.raised : "transparent"
        border { width: root.visualFocus ? 2 : 0; color: Theme.accent }
    }
    contentItem: Item {
        Grid {
            id: row
            anchors.centerIn: parent
            columns: root.stacked ? 1 : 2
            spacing: root.stacked ? 3 : 7
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter
            Icon { visible: root.symbol; name: root.symbol; color: root.ink; width: root.symbolSize; height: width }
            Text { visible: root.text; text: root.text; color: root.ink; font.pixelSize: root.stacked ? 12 : 13; font.bold: root.strong }
        }
    }
}
