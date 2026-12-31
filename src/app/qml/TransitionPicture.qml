import QtQuick

// A small picture of a transition: two pictures, half way from one to the other. It moves while `playing`.
Item {
    id: root
    property int kind: 1
    property bool playing: false
    readonly property real rest: kind === 2 || kind === 3 ? 0.3 : 0.5  // through black there is nothing to see half way
    property real at: rest
    clip: true
    onPlayingChanged: if (!playing) at = Qt.binding(() => rest)
    NumberAnimation on at { running: root.playing; from: 0; to: 1; duration: 1400; loops: Animation.Infinite; easing.type: Easing.InOutQuad }
    readonly property var mix: project.mixShown(kind, at)
    Rectangle { anchors.fill: parent; color: root.mix.white ? "white" : "black" }
    component Side: Item {
        id: side
        property var place
        property alias source: image.source
        x: Math.round((place?.left ?? 0) * root.width); y: Math.round((place?.top ?? 0) * root.height)
        width: Math.round((place?.right ?? 1) * root.width) - x; height: Math.round((place?.bottom ?? 1) * root.height) - y
        clip: true
        opacity: place?.strength ?? 1
        Image {
            id: image
            readonly property real size: side.place?.size ?? 1
            width: root.width * size; height: root.height * size
            x: root.width * ((side.place?.x ?? 0) + (1 - size) / 2) - side.x; y: root.height * ((side.place?.y ?? 0) + (1 - size) / 2) - side.y
            fillMode: Image.PreserveAspectCrop
        }
    }
    Side { place: root.mix.old; source: "qrc:/library/old.jpg" }
    Side { place: root.mix.fresh; source: "qrc:/library/fresh.jpg" }
}
