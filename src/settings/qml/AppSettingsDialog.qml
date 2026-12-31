import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// The settings of the program, for every project. What belongs to one project is in ProjectSettings.
// A change counts at once, so there is nothing to confirm.
Dialog {
    id: root
    signal helpWanted(string page)
    signal reportWanted()
    readonly property var pages: [
        { id: "general", name: qsTr("General"), symbol: "settings", help: "28-settings#general" },
        { id: "project", name: qsTr("Default project settings"), symbol: "clip", help: "28-settings#default-project-settings" },
        { id: "memory", name: qsTr("Memory and GPU"), symbol: "effects", help: "28-settings#memory-and-gpu" },
        { id: "storage", name: qsTr("Media storage"), symbol: "open", help: "28-settings#media-storage" },
        { id: "accounts", name: qsTr("AI and accounts"), symbol: "ai", help: "28-settings#ai-and-accounts" },
        { id: "about", name: qsTr("About"), symbol: "help", help: "24-program" }
    ]
    property string page: "general"
    function show(which) { if (which) page = which; open() }
    onPageChanged: { scroller.contentItem.contentY = 0; sure = "" }
    onAboutToShow: { sure = ""; if (youtube.signedIn) youtube.look() }
    onClosed: youtube.stopSigningIn()
    property string sure: ""  // what the person is asked to confirm

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 40, 860)
    height: Math.min(parent.height - 40, 640)
    modal: true
    focus: true
    padding: 0
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted(root.pages.find(p => p.id === root.page).help) }

    // Memory is counted the way Windows does it, in steps of 1024.
    function memoryText(mb) { return mb >= 1024 ? qsTr("%1 GB").arg((mb / 1024).toFixed(1)) : qsTr("%1 MB").arg(Math.round(mb)) }
    function sizeText(mb) { return mb >= 1000 ? qsTr("%1 GB").arg((mb / 1000).toFixed(1)) : qsTr("%1 MB").arg(Math.round(mb)) }

    component Words: Label { color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Quiet: Label { color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.topMargin: 6 }
    component Name: Label { color: Theme.quiet; Layout.preferredWidth: 130 }
    component Choice: ComboBox {
        property string label
        Accessible.name: label
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
        Layout.fillWidth: true
        Layout.preferredHeight: 34
    }
    component Page: ColumnLayout {
        property string name
        visible: root.page === name
        spacing: 10
        Layout.fillWidth: true
    }
    component Mode: AbstractButton {
        id: mode
        property int value
        property string about
        checked: appSettings.graphics === value
        Accessible.role: Accessible.RadioButton
        onClicked: appSettings.graphics = value
        padding: 10
        Layout.fillWidth: true
        contentItem: ColumnLayout {
            spacing: 2
            Label { text: mode.text; color: Theme.text; font.pixelSize: 13; Layout.fillWidth: true }
            Quiet { text: mode.about }
        }
        background: Rectangle { color: Theme.window; radius: 6; border { width: mode.checked || mode.visualFocus ? 2 : 1; color: mode.checked ? Theme.accent : Theme.line } }
    }
    // A place on the disk, with what can be done about it.
    component Place: Rectangle {
        id: place
        property string name
        property string about
        property string path
        property string warning
        property bool there: true
        default property alias buttons: row.data
        color: Theme.window
        radius: 6
        implicitHeight: inside.implicitHeight + 20
        Layout.fillWidth: true
        RowLayout {
            id: inside
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
            spacing: 8
            ColumnLayout {
                spacing: 2
                Layout.fillWidth: true
                Label { text: place.name; color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight; Layout.fillWidth: true }
                Quiet { text: place.about }
                Label { text: place.path; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle; Layout.fillWidth: true }
                Quiet { visible: text; text: place.warning; color: Theme.warning }
            }
            RowLayout { id: row; spacing: 4 }
        }
    }

    FolderDialog {
        id: chooser
        property string what
        onAccepted: what === "light" ? light.setFolder(selectedFolder) : appSettings.setFolder(what, selectedFolder)
    }
    function choose(what, name, from) { chooser.what = what; chooser.title = name; chooser.currentFolder = from; chooser.open() }

    contentItem: RowLayout {
        spacing: 0
        ColumnLayout {
            spacing: 2
            Layout.margins: 12
            Layout.preferredWidth: 196
            Layout.maximumWidth: 196
            Layout.alignment: Qt.AlignTop
            Label { text: qsTr("App settings"); color: Theme.text; font { pixelSize: 18; bold: true } Layout.margins: 8; Layout.bottomMargin: 10 }
            Repeater {
                model: root.pages
                AbstractButton {
                    id: entry
                    required property var modelData
                    text: modelData.name
                    checked: root.page === modelData.id
                    Accessible.role: Accessible.PageTab
                    onClicked: root.page = modelData.id
                    implicitHeight: 36
                    Layout.fillWidth: true
                    background: Rectangle { radius: 6; color: entry.checked ? Theme.raised : entry.hovered ? Theme.window : "transparent"; border { width: entry.visualFocus ? 2 : 0; color: Theme.accent } }
                    contentItem: RowLayout {
                        spacing: 8
                        Icon { name: entry.modelData.symbol; color: entry.checked ? Theme.accent : Theme.quiet; Layout.preferredWidth: 18; Layout.preferredHeight: 18; Layout.leftMargin: 8 }
                        Label { text: entry.text; color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                }
            }
        }
        Rectangle { implicitWidth: 1; color: Theme.line; Layout.fillHeight: true }
        ColumnLayout {
            spacing: 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            ScrollView {
                id: scroller
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 20
                Layout.bottomMargin: 8
                ColumnLayout {
                    width: scroller.availableWidth - 12  // room for the bar beside it

                    Page {
                        name: "general"
                        Heading { text: qsTr("When 360Editor starts"); Layout.topMargin: 0 }
                        Tick { text: qsTr("Open the project I worked on last"); checked: appSettings.openLast; onToggled: appSettings.openLast = checked; Layout.fillWidth: true }
                        Tick { text: qsTr("Show the first steps beside the picture"); checked: steps.on; onToggled: { checked ? steps.again() : steps.close(); checked = Qt.binding(() => steps.on) } Layout.fillWidth: true }
                        Heading { text: qsTr("Exports start with") }
                        RowLayout {
                            Name { text: qsTr("Format") }
                            Choice { label: qsTr("Usual export format"); model: exporter.formats; currentIndex: appSettings.format; onActivated: i => { appSettings.format = i; currentIndex = Qt.binding(() => appSettings.format) } }
                        }
                        RowLayout {
                            Name { text: qsTr("Quality") }
                            Choice { label: qsTr("Usual export quality"); model: [qsTr("Smaller file"), qsTr("Standard"), qsTr("Best, for more editing")]; currentIndex: appSettings.quality; onActivated: i => { appSettings.quality = i; currentIndex = Qt.binding(() => appSettings.quality) } }
                        }
                        Quiet { text: qsTr("You can choose others for one export. Exports for YouTube always use what YouTube asks for.") }
                        Heading { text: qsTr("Start over") }
                        PushButton { visible: root.sure !== "reset"; text: qsTr("Back to the original settings…"); onClicked: root.sure = "reset" }
                        Words { visible: root.sure === "reset"; text: qsTr("This puts back the settings under General, Default project settings and Memory and GPU, and the usual folders. Your projects, accounts and light copies stay as they are.") }
                        RowLayout {
                            visible: root.sure === "reset"
                            PushButton { text: qsTr("Keep mine"); onClicked: root.sure = "" }
                            PushButton { text: qsTr("Put them back"); highlighted: true; onClicked: { root.sure = ""; appSettings.reset() } }
                        }
                    }

                    Page {
                        name: "project"
                        Words { text: qsTr("Every new project starts with these. The project you have open keeps its own, which are under Project settings in the File menu.") }
                        Heading { text: qsTr("The finished video") }
                        RowLayout {
                            Name { text: qsTr("Picture shape") }
                            Choice {
                                readonly property var shapes: ["16:9", "9:16", "1:1"]
                                label: qsTr("Shape of new projects")
                                model: [qsTr("16:9 wide"), qsTr("9:16 phone"), qsTr("1:1 square")]
                                currentIndex: shapes.indexOf(appSettings.shape)
                                onActivated: i => { appSettings.shape = shapes[i]; currentIndex = Qt.binding(() => shapes.indexOf(appSettings.shape)) }
                            }
                        }
                        RowLayout {
                            Name { text: qsTr("Frame size") }
                            Choice {
                                label: qsTr("Frame size of new projects")
                                model: [qsTr("4K"), qsTr("1440p"), qsTr("1080p")]  // as exporter.sizeLines
                                currentIndex: exporter.sizeLines.indexOf(appSettings.lines)
                                onActivated: i => { appSettings.lines = exporter.sizeLines[i]; currentIndex = Qt.binding(() => exporter.sizeLines.indexOf(appSettings.lines)) }
                            }
                        }
                        RowLayout {
                            Name { text: qsTr("Frame rate") }
                            Choice {
                                function now() { return exporter.rateValues.findIndex(v => Math.abs(v - appSettings.fps) < 0.001) }
                                label: qsTr("Frame rate of new projects")
                                model: exporter.rates
                                currentIndex: now()
                                onActivated: i => { appSettings.fps = exporter.rateValues[i]; currentIndex = Qt.binding(now) }
                            }
                        }
                        Heading { text: qsTr("360 clips you add") }
                        Tick { text: qsTr("Remove shake"); checked: appSettings.steady; onToggled: appSettings.steady = checked; Layout.fillWidth: true }
                        Tick { text: qsTr("Keep the horizon level"); checked: appSettings.level; onToggled: appSettings.level = checked; Layout.fillWidth: true }
                        Quiet { text: qsTr("You can change this for each clip in its Steady tab.") }
                    }

                    Page {
                        id: memoryPage
                        name: "memory"
                        property var has: machine.look()
                        Timer { running: root.visible && root.page === "memory"; repeat: true; triggeredOnStart: true; interval: 2000; onTriggered: memoryPage.has = machine.look() }
                        Heading { text: qsTr("In use now"); Layout.topMargin: 0 }
                        Quiet { text: qsTr("360Editor uses %1 of this computer's %2 of memory.").arg(root.memoryText(memoryPage.has.used)).arg(root.memoryText(memoryPage.has.memory)) }
                        Quiet { visible: memoryPage.has.card !== ""; text: qsTr("Graphics card: %1. 360Editor uses %2 of its %3.").arg(memoryPage.has.card).arg(root.memoryText(memoryPage.has.cardUsed)).arg(root.memoryText(memoryPage.has.cardMemory)) }
                        Heading { text: qsTr("Limits for playing") }
                        LabelledSlider {
                            label: qsTr("Memory for pictures that wait to be played")
                            unit: qsTr(" MB")
                            from: appSettings.leastMemory; to: appSettings.mostMemory
                            value: appSettings.playMemory
                            onMoved: v => appSettings.playMemory = Math.round(v / 250) * 250
                            Layout.fillWidth: true
                        }
                        Quiet { text: qsTr("More makes 8K play more evenly. Less leaves room for other programs. Usually 750 MB. With a graphics card that decodes, this is memory of the card.") }
                        LabelledSlider {
                            label: qsTr("Other clips kept open")
                            unit: ""
                            from: 0; to: appSettings.mostOpen
                            value: appSettings.keepOpen
                            onMoved: v => appSettings.keepOpen = Math.round(v)
                            Layout.fillWidth: true
                        }
                        Quiet { text: qsTr("Going back to a clip that is still open is quicker, but an open 8K clip takes a good deal of memory. Usually 1. Choose 0 if your graphics card has little.") }
                        Quiet { text: qsTr("Tracking, AI and exporting take what they need on top of this.") }
                        Heading { text: qsTr("What the graphics card (GPU) does") }
                        Mode { value: 0; text: qsTr("Everything it can (recommended)"); about: qsTr("Decodes your clips, finds and follows subjects, and makes extra frames.") }
                        Mode { value: 1; text: qsTr("Video only"); about: qsTr("Finding, following and extra frames go to the processor. They take much longer, but leave the card's memory for video.") }
                        Mode { value: 2; text: qsTr("As little as possible"); about: qsTr("The processor decodes your clips too. For when the card or its driver gives trouble. 8K won't play smoothly without light copies.") }
                        Quiet { text: qsTr("The picture is always drawn by the card, and exports are always written by it where it can.") }
                        Heading { text: qsTr("Light copies") }
                        Tick { text: qsTr("Make light copies of every large clip"); checked: light.automatic; onToggled: light.automatic = checked; Layout.fillWidth: true }
                        Quiet { text: qsTr("Smaller copies that play smoothly on any computer. Exports always use the originals.") }
                    }

                    Page {
                        name: "storage"
                        Words { text: qsTr("Where 360Editor looks for your files and puts what it makes. Files that are there already are not moved, and you can still choose another place each time.") }
                        Repeater {
                            model: appSettings.folders
                            Place {
                                required property var modelData
                                name: modelData.name
                                about: modelData.about
                                path: modelData.path
                                warning: modelData.missing ? qsTr("This folder isn't there now. Until it is back, the usual one is used.") : ""
                                IconButton { visible: modelData.there; symbol: "open"; tip: qsTr("Show the folder for %1").arg(modelData.name); onClicked: Qt.openUrlExternally(modelData.url) }
                                IconButton { visible: modelData.chosen; symbol: "undo"; tip: qsTr("Use the usual folder for %1").arg(modelData.name); onClicked: appSettings.usualFolder(modelData.id) }
                                PushButton { text: qsTr("Choose…"); Accessible.name: qsTr("Choose the folder for %1").arg(modelData.name); onClicked: root.choose(modelData.id, modelData.name, modelData.url) }
                            }
                        }
                        Place {
                            name: qsTr("Light copies")
                            about: light.megabytes > 0 ? qsTr("Smaller copies of large clips. They take %1").arg(root.sizeText(light.megabytes)) : qsTr("Smaller copies of large clips. There are none now")
                            path: light.folder
                            PushButton { visible: light.megabytes > 0 && root.sure !== "light"; enabled: !light.deleting; text: qsTr("Delete all…"); onClicked: root.sure = "light" }
                            PushButton { text: qsTr("Choose…"); Accessible.name: qsTr("Choose the folder for %1").arg(qsTr("Light copies")); onClicked: root.choose("light", qsTr("Light copies"), appSettings.dataFolder) }
                        }
                        Words { visible: root.sure === "light"; text: qsTr("This deletes the light copies of all your projects. Your clips stay as they are, and you can make new copies.") }
                        RowLayout {
                            visible: root.sure === "light"
                            PushButton { text: qsTr("Keep them"); onClicked: root.sure = "" }
                            PushButton { text: qsTr("Delete copies"); highlighted: true; onClicked: { root.sure = ""; light.deleteAll() } }
                        }
                        Place {
                            name: qsTr("The program's own files")
                            about: qsTr("Unsaved work, the speech reader and what is known about your clips. This folder can't be changed")
                            path: root.localPath(appSettings.dataFolder)
                            IconButton { symbol: "open"; tip: qsTr("Show the program's own files"); onClicked: Qt.openUrlExternally(appSettings.dataFolder) }
                        }
                    }

                    Page {
                        name: "accounts"
                        Words { text: qsTr("All of this is optional. Your keys are kept with your Windows account and are never saved in a project.") }
                        AiAccounts { Layout.fillWidth: true }
                        Heading { text: qsTr("YouTube"); Layout.topMargin: 10 }
                        ChannelPanel { onHelpWanted: page => root.helpWanted(page); Layout.fillWidth: true }
                    }

                    Page {
                        name: "about"
                        readonly property var has: root.visible && root.page === "about" ? machine.look() : ({ system: "", card: "" })
                        id: aboutPage
                        Label { text: qsTr("360Editor"); color: Theme.text; font { pixelSize: 24; bold: true } }
                        Words { text: qsTr("Version %1").arg(appVersion) }
                        Quiet { text: qsTr("Edits 360 footage into ordinary video. Runs on %1%2.").arg(aboutPage.has.system).arg(aboutPage.has.card ? qsTr(" with %1").arg(aboutPage.has.card) : "") }
                        RowLayout {
                            PushButton { text: qsTr("All versions"); onClicked: root.helpWanted("RELEASE_NOTES") }
                            PushButton { text: qsTr("Save a problem report…"); onClicked: { root.close(); root.reportWanted() } }
                            PushButton { text: qsTr("Source code"); onClicked: Qt.openUrlExternally("https://github.com/Beenster99/360Editor") }
                        }
                        Heading { text: qsTr("What this version brings") }
                        Label {
                            text: root.visible && root.page === "about" ? help.release(appVersion) : ""
                            textFormat: Text.MarkdownText
                            color: Theme.text
                            wrapMode: Text.Wrap
                            onLinkActivated: link => link.startsWith("http") ? Qt.openUrlExternally(link) : root.helpWanted(link)
                            Layout.fillWidth: true
                        }
                        Quiet { text: qsTr("Made with open-source parts. Their names and licences are in the licenses folder beside the program. 360Editor is not made or approved by DJI.") }
                    }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Layout.margins: 12
                spacing: 8
                PushButton { text: qsTr("Help"); onClicked: root.helpWanted(root.pages.find(p => p.id === root.page).help) }
                PushButton { text: qsTr("Close"); highlighted: true; onClicked: root.close() }
            }
        }
    }
    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")) }
}
