import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// How one section turns into the next, or how the video begins or ends. `cut` counts the cuts: 0 is the start of
// the video, and one past the last section is its end.
Popup {
    id: root
    property int cut: -1
    readonly property bool first: cut === 0
    readonly property bool last: cut > 0 && cut === project.sectionCount
    readonly property var section: project.sections[cut] ?? null
    readonly property int kind: last ? (project.fadeOut > 0 ? 2 : 0) : section ? (first && section.entrance !== 2 && section.entrance !== 3 ? 0 : section.entrance) : 0
    readonly property real seconds: last ? project.fadeOut : section?.entranceSeconds ?? 1
    readonly property real cutTime: last ? project.timelineLength : section?.start ?? 0
    // How long it really takes: a section gives at most half of itself.
    readonly property real fitting: last ? project.fadeHalf : first ? section?.half ?? 0 : 2 * (section?.half ?? 0)

    // `kind` is an e360::Blend.
    readonly property var choices: first ? [
        { kind: 0, name: qsTr("Start at once"), symbol: "cut" },
        { kind: 2, name: qsTr("Fade in from black"), symbol: "fade" },
        { kind: 3, name: qsTr("Fade in from white"), symbol: "fade" }
    ] : last ? [
        { kind: 0, name: qsTr("End at once"), symbol: "cut" },
        { kind: 2, name: qsTr("Fade out to black"), symbol: "fade" }
    ] : [{ kind: 0, name: qsTr("Straight cut"), symbol: "cut" }].concat(Library.transitions)
    // `both` is what to say of a cut between two clips, with a place for the number of each.
    function nameOf(cut, both) {
        const all = project.sections, before = all[cut - 1], after = all[cut]
        if (cut >= project.mainCount && after) return qsTr("How section %1 begins").arg(after.number)  // over what lies below it
        return cut === 0 ? qsTr("How the video starts") : cut === all.length ? qsTr("How the video ends")
            : before?.empty ? qsTr("How section %1 begins").arg(after?.number ?? "") : after?.empty ? qsTr("How section %1 ends").arg(before?.number ?? "")
            : both.arg(before?.number ?? cut).arg(after?.number ?? cut + 1)
    }
    function choose(kind) { last ? project.fadeOut = kind ? 1 : 0 : project.setEntrance(cut, kind, seconds) }
    function setSeconds(s) { last ? project.fadeOut = s : project.setEntrance(cut, kind, s) }
    function play() {
        player.pause()
        project.goTo(Math.max(0, cutTime - (first ? 0 : fitting) - 0.7))
        player.play()
    }

    onOpened: list.positionViewAtIndex(Math.max(0, choices.findIndex(c => c.kind === kind)), ListView.Contain)
    focus: true  // for Escape
    padding: 14
    width: 264
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 8 }
    contentItem: ColumnLayout {
        spacing: 4
        Label {
            text: root.nameOf(root.cut, qsTr("From section %1 to %2"))
            color: Theme.text; font { pixelSize: 13; bold: true }
            Layout.bottomMargin: 4
        }
        ListView {
            id: list
            Layout.fillWidth: true
            implicitHeight: Math.min(contentHeight, 7.5 * 36)  // half a row more says that there is more
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
            model: root.choices
            delegate: AbstractButton {
                id: choice
                required property var modelData
                text: modelData.name
                checked: root.kind === modelData.kind
                Accessible.role: Accessible.RadioButton
                width: list.width - (list.contentHeight > list.height ? 12 : 0)
                implicitHeight: 32
                onClicked: root.choose(modelData.kind)
                background: Rectangle { radius: 5; color: choice.checked ? Theme.clip : choice.hovered ? Theme.line : "transparent"; border { width: choice.visualFocus ? 2 : 0; color: Theme.accent } }
                contentItem: RowLayout {
                    spacing: 10
                    Item {
                        Layout.leftMargin: 8; Layout.preferredWidth: 32; Layout.preferredHeight: 20
                        Icon { visible: !picture.visible; anchors.centerIn: parent; name: choice.modelData.symbol ?? "" }
                        TransitionPicture { id: picture; visible: !choice.modelData.symbol; anchors.fill: parent; kind: choice.modelData.kind; playing: choice.hovered }
                    }
                    Label { text: choice.text; color: Theme.text; font.pixelSize: 13; Layout.fillWidth: true }
                    Icon { visible: choice.checked; name: "tick"; Layout.rightMargin: 8; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
                }
            }
        }
        LabelledSlider {
            visible: root.kind !== 0
            label: qsTr("Length"); unit: qsTr(" s"); decimals: 1
            from: 0.2; to: 4
            value: root.seconds
            onMoved: v => root.setSeconds(Math.round(v * 10) / 10)
            Layout.fillWidth: true; Layout.topMargin: 8
        }
        Label {
            visible: root.kind !== 0 && root.fitting < root.seconds - 0.05
            text: qsTr("Takes %1 s here, because a section is short.").arg(root.fitting.toFixed(1))
            color: Theme.warning; font.pixelSize: 12; wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        PushButton { text: qsTr("Play it"); onClicked: root.play(); Layout.fillWidth: true; Layout.topMargin: 8 }
        PushButton {
            visible: !root.first && !root.last && project.sectionCount > 2
            text: qsTr("Use for every cut")
            onClicked: project.setAllEntrances(root.kind, root.seconds)
            Layout.fillWidth: true
        }
    }
}
