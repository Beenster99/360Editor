import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// How the view travels from keyframe `index` to the next: a ready-made way, or a curve pulled into shape.
Popup {
    id: root
    property int index: -1
    readonly property var way: project.moves[index] ?? null
    property int section: -1
    onAboutToShow: section = project.section
    // The move can go away: undone, removed, or left behind when playing runs on into the next section.
    Connections {
        target: project
        function onChanged() { if (root.visible && (!root.way || project.section !== root.section)) root.close() }
    }

    // `ease` is an e360::Ease. 5 is a drawn curve, and the ones here are good places to start from.
    readonly property var ways: [
        { name: qsTr("Smooth"), ease: 0, curve: [1 / 3, 0, 2 / 3, 1], about: qsTr("Flows on through keyframes, and slows down where the move turns or ends.") },
        { name: qsTr("Constant speed"), ease: 1, curve: [1 / 3, 1 / 3, 2 / 3, 2 / 3], about: qsTr("The same speed all the way.") },
        { name: qsTr("Gentle start"), ease: 2, curve: [1 / 3, 0, 2 / 3, 1 / 3], about: qsTr("Starts slowly and arrives at full speed.") },
        { name: qsTr("Gentle stop"), ease: 3, curve: [1 / 3, 2 / 3, 2 / 3, 1], about: qsTr("Leaves at full speed and slows down.") },
        { name: qsTr("Gentle both"), ease: 5, curve: [0.6, 0, 0.4, 1], about: qsTr("Starts and stops slowly, even in the middle of a longer move.") },
        { name: qsTr("Snap"), ease: 5, curve: [0.9, 0, 0.1, 1], about: qsTr("Waits, whips round and settles.") },
        { name: qsTr("Overshoot"), ease: 5, curve: [0.35, 1.4, 0.65, 1], about: qsTr("Goes a little too far and comes back.") },
        { name: qsTr("Jump"), ease: 4, curve: [0, 0, 1, 1], about: qsTr("Stays still, then cuts to the next view.") }
    ]
    function wayOf(move) {
        return ways.find(w => move && w.ease === move.ease && (w.ease !== 5 || w.curve.every((v, i) => Math.abs(v - move.curve[i]) < 1e-6)))
    }
    function nameOf(move) { return wayOf(move)?.name ?? qsTr("Own curve") }
    function play() {
        player.pause()
        player.seek(way.from)
        player.play()
    }

    focus: true
    padding: 14
    width: 548
    margins: 8
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 8 }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label { text: qsTr("Move from keyframe %1 to %2").arg(root.index + 1).arg(root.index + 2); color: Theme.text; font { pixelSize: 13; bold: true } Layout.fillWidth: true }
            Label { text: qsTr("%1 s").arg(((root.way?.to ?? 0) - (root.way?.from ?? 0)).toFixed(1)); color: Theme.quiet; font.pixelSize: 12 }
        }
        RowLayout {
            spacing: 12
            GridLayout {
                columns: 2
                columnSpacing: 6; rowSpacing: 6
                Repeater {
                    model: root.ways
                    AbstractButton {
                        id: choice
                        required property var modelData
                        text: modelData.name
                        checked: root.wayOf(root.way) === modelData
                        Accessible.role: Accessible.RadioButton
                        Layout.preferredWidth: 138; Layout.preferredHeight: 42
                        onClicked: project.setMove(root.index, modelData.ease, modelData.ease === 5 ? modelData.curve : [])
                        background: Rectangle { radius: 5; color: choice.checked ? Theme.clip : choice.hovered ? Theme.line : Theme.raised; border { width: choice.visualFocus ? 2 : 0; color: Theme.accent } }
                        contentItem: RowLayout {
                            spacing: 10
                            CurveShape { way: choice.modelData; Layout.leftMargin: 10; Layout.preferredWidth: 22; Layout.preferredHeight: 18 }
                            Label { text: choice.text; color: Theme.text; font.pixelSize: 12; Layout.fillWidth: true }
                        }
                    }
                }
            }
            CurveEditor {
                way: root.way
                now: root.way ? (player.position - root.way.from) / (root.way.to - root.way.from) : -1
                onShaped: curve => project.setMove(root.index, 5, curve)
                Layout.fillWidth: true; Layout.fillHeight: true
            }
        }
        Label {
            text: root.wayOf(root.way)?.about ?? qsTr("Your own curve. Where it is steep, the view moves fast.")
            color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight
            Layout.fillWidth: true
        }
        RowLayout {
            spacing: 8
            PushButton { text: qsTr("Play it"); onClicked: root.play(); Layout.fillWidth: true; Layout.preferredWidth: 1 }
            PushButton { text: qsTr("Use for every move"); enabled: project.moves.length > 1; onClicked: project.setAllMoves(root.index); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
    }
}
