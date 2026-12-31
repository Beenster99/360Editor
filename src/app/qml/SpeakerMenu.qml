import QtQuick
import QtQuick.Controls
import "."

// Who speaks in a stretch of speech: the first person, the second, or nobody who counts.
Menu {
    id: root
    property var part: ({ time: 0, who: 0, off: false })
    function ask(item, which) { part = which; popup(item, 0, item.height) }
    component Choice: MenuItem { checkable: true }
    Choice { text: qsTr("Person 1"); checked: !root.part.off && root.part.who === 1; onTriggered: voice.give(root.part.time, 1) }
    Choice { text: qsTr("Person 2"); checked: !root.part.off && root.part.who === 2; onTriggered: voice.give(root.part.time, 2) }
    Choice { text: qsTr("Leave it out"); checked: root.part.off; onTriggered: voice.toggle(root.part.time) }
}
