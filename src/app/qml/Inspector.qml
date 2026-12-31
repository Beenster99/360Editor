import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The settings of the clip, one tab for each kind. A new feature adds a tab here and a page below.
Rectangle {
    id: root
    required property var view
    color: Theme.panel
    signal musicWanted()
    signal ridesWanted()
    signal evenColorsWanted()
    signal helpWanted()
    readonly property var tabs: [
        { id: "view", name: qsTr("View"), help: "02-look-around", only360: true },
        { id: "track", name: qsTr("Track"), help: "09-track", only360: true, moving: true },
        { id: "steady", name: qsTr("Steady"), help: "05-stabilise", only360: true, moving: true },
        { id: "color", name: qsTr("Colour"), help: "11-colour", only360: false },
        { id: "effects", name: qsTr("Effects"), help: "16-effects", only360: false },
        { id: "sound", name: qsTr("Sound"), help: "14-sound", only360: false, moving: true },
        { id: "clip", name: qsTr("Clip"), help: "15-speed", only360: false }
    ]
    readonly property var shown: tabs.filter(t => (player.is360 || !t.only360) && !(player.photo && t.moving))
    property string chosen: "view"
    readonly property var tab: shown.find(t => t.id === chosen) ?? shown[0]
    readonly property bool still: player.photo && project.previewing  // one picture: nothing moves

    // A chosen title has its settings here, in place of the clip's.
    readonly property bool titled: project.title >= 0 && !project.previewing
    readonly property bool musical: project.music >= 0 && !project.previewing
    readonly property bool riding: gps.open && !project.previewing
    onRidingChanged: if (riding) wordy = clever = false
    // So does the transcript, until the person closes it.
    property bool wordy: false
    readonly property bool reading: wordy && !titled && !musical && !riding
    // And what an AI can help with.
    property bool clever: false
    readonly property bool aided: clever && !titled && !musical && !riding && !reading
    readonly property bool apart: titled || musical || riding || reading || aided
    // Empty space on the timeline has nothing to set.
    readonly property bool nothing: project.inSpace && !apart
    signal subtitlesWanted()
    signal publishWanted()
    signal accountsWanted()
    function openTab(id) { project.title = project.music = -1; gps.open = wordy = clever = false; chosen = id }
    function openTranscript() { project.title = project.music = -1; gps.open = clever = false; wordy = true }
    function openAi(page) { project.title = project.music = -1; gps.open = wordy = false; clever = true; aiPanel.page = page }

    component Page: ColumnLayout {
        property string page
        visible: root.apart ? page === (root.titled ? "title" : root.musical ? "music" : root.riding ? "gps" : "") : root.tab.id === page
        Layout.fillWidth: true
        Layout.margins: 16
        spacing: Theme.gap
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            visible: root.apart
            Layout.margins: 8; Layout.leftMargin: 16
            Label { text: root.titled ? qsTr("Title") : root.musical ? (project.musics[project.music]?.link ? qsTr("Sound of a clip") : qsTr("Music")) : root.riding ? qsTr("GPS") : root.reading ? qsTr("Transcript and captions") : qsTr("AI"); color: Theme.text; font { pixelSize: 14; bold: true } Layout.fillWidth: true }
            IconButton { symbol: "clear"; tip: qsTr("Back to the settings of the clip"); onClicked: { if (root.reading) root.wordy = false; else if (root.aided) root.clever = false; project.title = project.music = -1; gps.open = false } }
        }
        // With several clips, everything below belongs to one of them.
        Label {
            visible: !root.apart && (project.mediaCount > 1 || project.sectionCount > 1)
            Layout.fillWidth: true
            Layout.topMargin: 10; Layout.leftMargin: 16; Layout.rightMargin: 16
            elide: Text.ElideMiddle
            color: Theme.quiet
            font.pixelSize: 12
            text: project.previewing ? qsTr("Clip: %1").arg(player.title) : project.inSpace ? qsTr("Empty space") : qsTr("Section %1 of %2: %3").arg(project.sections[project.section]?.number ?? 1).arg(project.clipCount).arg(player.title)
        }
        RowLayout {
            visible: !root.apart && !root.nothing
            Layout.fillWidth: true
            Layout.margins: 6
            spacing: 2
            Repeater {
                model: root.shown
                IconButton {
                    required property var modelData
                    stacked: true
                    symbol: modelData.id
                    text: modelData.name
                    checked: root.tab.id === modelData.id
                    Accessible.role: Accessible.PageTab
                    onClicked: root.chosen = modelData.id
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Rectangle { visible: parent.checked; anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter } width: 28; height: 2; radius: 1; color: Theme.accent }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        TranscriptPanel { visible: root.reading; onSubtitlesWanted: root.subtitlesWanted(); Layout.fillWidth: true; Layout.fillHeight: true; Layout.margins: 12 }
        AiPanel { id: aiPanel; visible: root.aided; onPublishWanted: root.publishWanted(); onSettingsWanted: root.accountsWanted(); Layout.fillWidth: true; Layout.fillHeight: true; Layout.margins: 12 }
        Label {
            visible: root.nothing
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.margins: 16
            wrapMode: Text.Wrap; color: Theme.quiet; font.pixelSize: 12
            text: qsTr("The video is black and silent here. Drag a clip into this space, drag its yellow handle to change how long it is, or press Delete to close it.")
        }
        ScrollView {
            visible: !root.reading && !root.aided && !root.nothing
            // Every page starts at its top, also when the one before was scrolled down.
            readonly property string page: root.titled ? "title" : root.musical ? "music" : root.tab.id
            onPageChanged: contentItem.contentY = 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                Page {
                    page: "view"
                    ViewPresets { Layout.fillWidth: true }
                    Label { text: qsTr("Camera"); color: Theme.text; font.bold: true; Layout.topMargin: 4 }
                    LabelledSlider { label: qsTr("Pan"); from: -180; to: 180; value: root.view.yaw; onMoved: v => root.view.yaw = v; Layout.fillWidth: true }
                    LabelledSlider { label: qsTr("Tilt"); from: -90; to: 90; value: root.view.pitch; onMoved: v => root.view.pitch = v; Layout.fillWidth: true }
                    LabelledSlider { label: qsTr("Roll"); from: -180; to: 180; value: root.view.roll; onMoved: v => root.view.roll = v; Layout.fillWidth: true }
                    LabelledSlider { label: qsTr("Field of view"); from: 20; to: root.view.maxFov; value: root.view.fov; onMoved: v => root.view.fov = v; Layout.fillWidth: true }
                    LabelledSlider { label: qsTr("Soften edges"); unit: "%"; from: 0; to: 100; value: Math.min(100, root.view.wide * 100); onMoved: v => root.view.wide = v / 100; Layout.fillWidth: true }
                    PushButton { text: qsTr("Reset view"); onClicked: project.resetView(); Layout.fillWidth: true }
                    ReadyMovesPanel { visible: !root.still; Layout.fillWidth: true; Layout.topMargin: 4 }
                    MotionBlurPanel { visible: !root.still; Layout.fillWidth: true; Layout.topMargin: 4 }
                    FramingPanel { visible: !root.still; Layout.fillWidth: true; Layout.topMargin: 8 }
                }
                Page { page: "title"; TitlePanel { Layout.fillWidth: true } }
                Page { page: "music"; MusicPanel { Layout.fillWidth: true } }
                Page { page: "gps"; GpsPanel { onFilesWanted: root.ridesWanted(); Layout.fillWidth: true } }
                Page { page: "sound"; SoundPanel { onMusicWanted: root.musicWanted(); onWordsWanted: root.openTranscript(); Layout.fillWidth: true } }
                Page {
                    page: "track"
                    TrackPanel { Layout.fillWidth: true }
                    VoicePanel { Layout.fillWidth: true; Layout.topMargin: 12 }
                    ReframePanel { Layout.fillWidth: true; Layout.topMargin: 12 }
                }
                Page { page: "steady"; StabilizePanel { Layout.fillWidth: true } }
                Page { page: "color"; ColorPanel { onEvenWanted: root.evenColorsWanted(); Layout.fillWidth: true } }
                Page { page: "effects"; EffectsPanel { Layout.fillWidth: true } CleanPanel { Layout.fillWidth: true; Layout.topMargin: 12 } }
                Page {
                    page: "clip"
                    SpeedPanel { visible: !player.photo; Layout.fillWidth: true }
                    FramingPanel { visible: !player.is360 && !root.still; Layout.fillWidth: true; Layout.topMargin: 8 }
                    ClipPanel { Layout.fillWidth: true; Layout.topMargin: 8 }
                    LightPanel { visible: !player.photo; Layout.fillWidth: true; Layout.topMargin: 8 }
                    JoinPanel { visible: player.is360 && !player.photo; Layout.fillWidth: true; Layout.topMargin: 8 }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        IconButton { symbol: "help"; text: qsTr("Help with this"); tip: qsTr("Opens the help page for these settings"); onClicked: root.helpWanted(); Layout.margins: 4; Layout.leftMargin: 8 }
    }
}
