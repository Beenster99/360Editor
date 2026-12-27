import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import E360
import "."

// The person's channel, who may watch the next video, and the uploads. The window can be closed meanwhile: they go on.
Dialog {
    id: root
    signal helpWanted(string page)
    signal started()
    property bool offering: false  // opened to send something, not only to look
    function offer() { offering = true; open() }
    function look() { offering = false; open() }

    readonly property var audiences: ["private", "unlisted", "public", "later"]
    readonly property bool later: audience.currentIndex === 3
    property var days: []
    property var now: new Date()
    readonly property date moment: { const d = new Date(days[day.currentIndex] ?? now); d.setHours(Math.floor(hour.currentIndex / 4), hour.currentIndex % 4 * 15, 0, 0); return d }
    readonly property bool inTime: !later || moment > now

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 40, 640)
    height: Math.min(parent.height - 40, implicitHeight)
    modal: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: {
        now = new Date()
        const all = []
        for (let i = 0; i < 180; ++i) all.push(new Date(now.getFullYear(), now.getMonth(), now.getDate() + i))
        days = all
        day.currentIndex = 1
        hour.currentIndex = 72
        audience.currentIndex = 0
        children.checked = false
        if (youtube.signedIn) youtube.look()
    }
    onClosed: youtube.stopSigningIn()
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted("27-upload") }
    Timer { running: root.visible; repeat: true; interval: 10000; onTriggered: root.now = new Date() }

    FileDialog {
        id: keyPicker
        title: qsTr("Choose the key file from Google")
        nameFilters: [qsTr("Key files (*.json)")]
        onAccepted: youtube.useKeyFile(selectedFile)
    }

    component Words: Label { color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true }
    component Choice: ComboBox {
        property string label
        Accessible.name: label
        palette.dark: Theme.quiet
        popup.palette.window: Theme.raised
        popup.palette.base: Theme.raised
        palette.highlight: Theme.accent
        palette.light: Theme.line
        palette.midlight: Theme.line
        Layout.preferredHeight: 34
    }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        Label { text: qsTr("Upload to YouTube"); color: Theme.text; font { pixelSize: 18; bold: true } }

        // The channel.
        ColumnLayout {
            visible: !youtube.hasKey
            spacing: 8
            Words { text: qsTr("To upload from here, you need a free key of your own from Google. You make it once, in about ten minutes. Until then, use Make the folder and upload it on YouTube yourself.") }
            RowLayout {
                spacing: 8
                PushButton { text: qsTr("How to make a key"); onClicked: root.helpWanted("27-upload#make-your-key") }
                PushButton { text: qsTr("Choose the key file…"); highlighted: true; onClicked: keyPicker.open() }
            }
        }
        ColumnLayout {
            visible: youtube.hasKey && !youtube.signedIn
            spacing: 8
            Words { text: youtube.signingIn ? qsTr("Your browser shows Google's page. Sign in there, then come back.") : qsTr("Your key is in place. Now sign in to Google in your browser. 360Editor never sees your password.") }
            RowLayout {
                spacing: 8
                PushButton { visible: !youtube.signingIn; text: qsTr("Sign in"); highlighted: true; onClicked: youtube.signIn() }
                PushButton { visible: youtube.signingIn; text: qsTr("Stop waiting"); onClicked: youtube.stopSigningIn() }
                PushButton { visible: !youtube.signingIn; text: qsTr("Use another key"); onClicked: youtube.forgetKey() }
            }
        }
        RowLayout {
            visible: youtube.signedIn
            spacing: 8
            Words { text: youtube.channel ? qsTr("Your channel: %1").arg(youtube.channel) : qsTr("You are signed in.") }
            PushButton { text: qsTr("Sign out"); onClicked: youtube.signOut() }
        }
        Words { visible: youtube.problem !== ""; text: youtube.problem; color: Theme.warning }

        // The next video.
        ColumnLayout {
            visible: root.offering && youtube.signedIn
            spacing: 8
            Rectangle { implicitHeight: 1; color: Theme.line; Layout.fillWidth: true }
            Heading { text: qsTr("Who can watch it") }
            RowLayout {
                spacing: 8
                Choice { id: audience; label: qsTr("Who can watch the video"); model: [qsTr("Only me (private)"), qsTr("People with the link (unlisted)"), qsTr("Everyone (public)"), qsTr("Everyone, from a day I choose")]; Layout.preferredWidth: 260 }
                Choice { id: day; visible: root.later; label: qsTr("Day"); model: root.days.map(d => d.toLocaleDateString(Qt.locale(), "ddd d MMM yyyy")); Layout.preferredWidth: 160 }
                Choice {
                    id: hour
                    visible: root.later
                    label: qsTr("Time")
                    model: Array.from({ length: 96 }, (_, i) => new Date(2000, 0, 1, Math.floor(i / 4), i % 4 * 15).toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
                    Layout.preferredWidth: 110
                }
            }
            Words { visible: !root.inTime; text: qsTr("This time has passed."); color: Theme.warning }
            Words { visible: audience.currentIndex === 0; text: qsTr("You can look at it on YouTube first, and make it public there."); color: Theme.quiet; font.pixelSize: 12 }
            Tick { id: children; text: qsTr("This video is made for children"); Layout.fillWidth: true }
            Words {
                visible: publish.playlist.trim() !== "" && youtube.playlists.length > 0 && !youtube.playlists.some(p => p.trim().toLowerCase() === publish.playlist.trim().toLowerCase())
                text: qsTr("Your channel has no playlist called %1. Your playlists: %2").arg(publish.playlist).arg(youtube.playlists.slice(0, 12).join(", "))
                color: Theme.warning
            }
            Words { text: qsTr("By uploading, you confirm that you may publish this video and that it follows YouTube's terms and community guidelines."); color: Theme.quiet; font.pixelSize: 12 }
            PushButton {
                text: qsTr("Make the video and upload it")
                highlighted: true
                enabled: publish.ready && exporter.ready && root.inTime
                onClicked: {
                    root.now = new Date()
                    if (!root.inTime) return
                    const to = root.audiences[audience.currentIndex]
                    exporter.youtube = true
                    if (publish.upload(root.later ? "private" : to, root.later ? root.moment : new Date(NaN), children.checked).toString() === "") return
                    root.offering = false
                    root.started()
                }
            }
        }

        // The uploads.
        Rectangle { visible: list.count > 0; implicitHeight: 1; color: Theme.line; Layout.fillWidth: true }
        Label { visible: list.count === 0 && !root.offering; text: qsTr("No uploads yet. Choose Publish, then Upload."); color: Theme.quiet }
        ListView {
            id: list
            visible: count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: Math.min(contentHeight, 90)
            implicitHeight: contentHeight
            clip: true
            spacing: 6
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { id: bar }
            model: uploader.uploads.length
            delegate: Rectangle {
                id: card
                required property int index
                readonly property var item: uploader.uploads[index] ?? ({ name: "", detail: "", state: "", problem: "", page: "" })
                readonly property bool sends: item.state === "sending"
                readonly property bool open: ["making", "waiting", "sending", "dressing"].includes(item.state)
                width: list.width - (bar.visible && bar.size < 1 ? 12 : 0)
                height: words.implicitHeight + 20
                radius: 6
                color: Theme.window
                border { width: sends ? 1 : 0; color: Theme.accent }
                ColumnLayout {
                    id: words
                    anchors { left: parent.left; right: buttons.left; top: parent.top; margins: 10 }
                    spacing: 4
                    Label { text: card.item.name; color: Theme.text; elide: Text.ElideRight; Layout.fillWidth: true }
                    Label { text: card.item.detail; color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                    ProgressBar { visible: card.sends; value: uploader.progress; palette.dark: Theme.accent; palette.midlight: Theme.line; Layout.fillWidth: true }
                    Label {
                        function soon(s) { return s < 0 ? "" : " · " + (s < 60 ? qsTr("Less than a minute left") : s < 5400 ? qsTr("About %1 min left").arg(Math.round(s / 60)) : qsTr("About %1 hours left").arg((s / 3600).toFixed(1))) }
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: card.sends ? Theme.text : Theme.quiet
                        text: card.sends ? Math.floor(uploader.progress * 100) + "%" + soon(uploader.secondsLeft)
                            : card.item.state === "making" ? qsTr("The video is being made. The export queue shows how far it is.")
                            : card.item.state === "waiting" ? (youtube.signedIn ? qsTr("Waiting") : qsTr("Waits until you are signed in"))
                            : card.item.state === "dressing" ? qsTr("The video is there. Adding what goes with it…")
                            : card.item.state === "done" ? qsTr("On YouTube. It may take a while before every size can be watched.")
                            : card.item.state === "stopped" ? qsTr("Stopped") : qsTr("Not uploaded")
                    }
                    Label { visible: card.item.problem !== ""; text: card.item.problem; color: Theme.warning; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Label { visible: uploader.hitch !== "" && (card.sends || card.item.state === "dressing"); text: qsTr("%1 It tries again by itself.").arg(uploader.hitch); color: Theme.warning; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                }
                RowLayout {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    PushButton { visible: card.item.page.toString() !== ""; text: qsTr("Open in YouTube Studio"); onClicked: Qt.openUrlExternally(card.item.page) }
                    PushButton { visible: card.open; text: qsTr("Stop"); onClicked: uploader.stop(card.index) }
                    PushButton { visible: card.item.state === "stopped" || card.item.state === "failed"; text: qsTr("Carry on"); onClicked: uploader.again(card.index) }
                    IconButton { visible: !card.open; symbol: "clear"; symbolSize: 16; tip: qsTr("Take it off the list. What is on YouTube stays there"); onClicked: uploader.remove(card.index) }
                }
            }
        }
        Words { visible: uploader.running; text: qsTr("You can close this and go on editing. If you close the program, the upload carries on the next time you start it."); color: Theme.quiet }
        RowLayout {
            spacing: 8
            Layout.alignment: Qt.AlignRight
            PushButton { visible: youtube.hasKey; text: qsTr("Help"); onClicked: root.helpWanted("27-upload") }
            PushButton { text: qsTr("Close"); onClicked: root.close() }
        }
    }
}
