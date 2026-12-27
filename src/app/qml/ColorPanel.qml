import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Filters, adjustments, matching and LUTs. `colors` stores them with the project and draws them.
ColumnLayout {
    id: root
    spacing: 8
    signal evenWanted()
    function value(name) { colors.version; return colors.value(name) }

    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    component Note: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Problem: Label { visible: text !== ""; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
    // `name` is one of colors' numbers. Zero is the middle.
    component Adjust: LabelledSlider {
        property string name
        from: -100; to: 100; unit: ""
        value: root.value(name) * 100
        onMoved: v => colors.set(name, Math.round(v) / 100)
        Layout.fillWidth: true
    }
    component Strength: LabelledSlider {
        property string name
        label: qsTr("Strength"); unit: "%"; from: 0; to: 100
        value: root.value(name) * 100
        onMoved: v => colors.set(name, Math.round(v) / 100)
        Layout.fillWidth: true
    }

    PushButton { visible: colors.clipCount > 1; text: qsTr("Even out all clips…"); onClicked: root.evenWanted(); Layout.fillWidth: true }
    Heading { text: qsTr("Filmed in"); Layout.topMargin: 4 }
    ComboBox {
        id: filmed
        Layout.fillWidth: true
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
        model: colors.profiles
        textRole: "name"; valueRole: "id"
        currentIndex: colors.profiles.findIndex(p => p.id === colors.profile)
        Accessible.name: qsTr("Filmed in")
        onActivated: index => { colors.profile = colors.profiles[index].id; currentIndex = Qt.binding(() => colors.profiles.findIndex(p => p.id === colors.profile)) }
    }
    Note { text: colors.profile !== "normal" ? qsTr("Turned into normal colour.") : colors.profileFound ? qsTr("Shown as it was recorded.") : qsTr("If the clip looks grey and flat, choose its log profile.") }

    Heading { text: qsTr("Filter") }
    GridLayout {
        columns: 2
        columnSpacing: 8; rowSpacing: 8
        Layout.fillWidth: true
        Repeater {
            model: [{ id: "", name: qsTr("None") }].concat(colors.filters)
            PushButton {
                required property var modelData
                text: modelData.name
                highlighted: root.value("filter") === modelData.id
                Accessible.checked: highlighted
                onClicked: colors.set("filter", modelData.id)
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
        }
    }
    Strength { visible: root.value("filter") !== ""; name: "filterAmount" }

    Heading { text: qsTr("Adjust") }
    Adjust { label: qsTr("Exposure"); name: "exposure"; from: -3; to: 3; decimals: 1; value: root.value("exposure"); onMoved: v => colors.set("exposure", Math.round(v * 20) / 20) }
    Adjust { label: qsTr("Contrast"); name: "contrast" }
    Adjust { label: qsTr("Highlights"); name: "highlights" }
    Adjust { label: qsTr("Shadows"); name: "shadows" }
    Adjust { label: qsTr("Temperature"); name: "temperature" }
    Adjust { label: qsTr("Tint"); name: "tint" }
    Adjust { label: qsTr("Saturation"); name: "saturation" }

    Heading { text: qsTr("Match another clip") }
    Note {
        text: colors.matching ? qsTr("Comparing the two…")
            : colors.matchedTo ? qsTr("Matched to %1").arg(colors.matchedTo)
            : qsTr("Makes this clip look like one from another camera. Show a typical view first.")
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        PushButton { text: colors.matchedTo ? qsTr("Match again") : qsTr("Choose a clip to match"); enabled: !colors.matching; onClicked: matchPicker.open(); Layout.fillWidth: true }
        PushButton { visible: colors.matchedTo !== ""; text: qsTr("Remove match"); onClicked: colors.clearMatch() }
    }
    Strength { visible: colors.matchedTo !== ""; name: "matchAmount" }
    Problem { text: colors.matchProblem }

    Heading { text: qsTr("LUT") }
    Note { text: colors.lut || qsTr("Applies a look saved in a .cube file.") }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        PushButton { text: colors.lut ? qsTr("Change LUT") : qsTr("Choose a LUT"); onClicked: lutPicker.open(); Layout.fillWidth: true }
        PushButton { visible: colors.lut !== ""; text: qsTr("Remove LUT"); onClicked: colors.clearLut() }
    }
    Strength { visible: colors.lut !== ""; name: "lutAmount" }
    Problem { text: colors.lutProblem }

    PushButton { text: qsTr("Reset colour"); enabled: colors.any; onClicked: colors.reset(); Layout.fillWidth: true; Layout.topMargin: 10 }

    FileDialog {
        id: matchPicker
        title: qsTr("Choose a clip or picture to match")
        nameFilters: [qsTr("Video and pictures (*.mp4 *.mov *.m4v *.mkv *.osv *.jpg *.jpeg *.png *.MP4 *.MOV *.OSV *.JPG)"), qsTr("All files (*)")]
        onAccepted: colors.matchTo(selectedFile)
    }
    FileDialog {
        id: lutPicker
        title: qsTr("Choose a LUT")
        nameFilters: [qsTr("LUT files (*.cube *.CUBE)"), qsTr("All files (*)")]
        onAccepted: colors.chooseLut(selectedFile)
    }
}
