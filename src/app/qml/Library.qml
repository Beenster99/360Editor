pragma Singleton
import QtQuick

// What there is to choose from, for the libraries and for the places where the same things are chosen or adjusted.
QtObject {
    // `kind` is an e360::Blend. `ends` can also begin or end the video.
    readonly property var transitions: [
        { kind: 1, group: qsTr("Fades"), name: qsTr("Dissolve"), about: qsTr("One picture turns into the other") },
        { kind: 2, group: qsTr("Fades"), name: qsTr("Through black"), ends: true, about: qsTr("The picture fades away, and the next one appears") },
        { kind: 3, group: qsTr("Fades"), name: qsTr("Through white"), ends: true, about: qsTr("Like a flash of light") },
        { kind: 19, group: qsTr("Fades"), name: qsTr("Zoom in"), about: qsTr("The picture comes closer until the next one shows") },
        { kind: 20, group: qsTr("Fades"), name: qsTr("Zoom out"), about: qsTr("The next picture comes from close by") },
        { kind: 4, group: qsTr("Wipes"), name: qsTr("Wipe"), about: qsTr("The next picture is uncovered from the left") },
        { kind: 5, group: qsTr("Wipes"), name: qsTr("Wipe left"), about: qsTr("The next picture is uncovered from the right") },
        { kind: 6, group: qsTr("Wipes"), name: qsTr("Wipe up"), about: qsTr("The next picture is uncovered from the bottom") },
        { kind: 7, group: qsTr("Wipes"), name: qsTr("Wipe down"), about: qsTr("The next picture is uncovered from the top") },
        { kind: 8, group: qsTr("Wipes"), name: qsTr("Doors"), about: qsTr("The next picture opens from the middle to both sides") },
        { kind: 9, group: qsTr("Wipes"), name: qsTr("Letterbox"), about: qsTr("The next picture opens from the middle, up and down") },
        { kind: 10, group: qsTr("Wipes"), name: qsTr("Box"), about: qsTr("The next picture grows out of the middle") },
        { kind: 11, group: qsTr("Slides"), name: qsTr("Slide left"), about: qsTr("The next picture comes in over the old one") },
        { kind: 12, group: qsTr("Slides"), name: qsTr("Slide right"), about: qsTr("The next picture comes in over the old one") },
        { kind: 13, group: qsTr("Slides"), name: qsTr("Slide up"), about: qsTr("The next picture comes in over the old one") },
        { kind: 14, group: qsTr("Slides"), name: qsTr("Slide down"), about: qsTr("The next picture comes in over the old one") },
        { kind: 15, group: qsTr("Pushes"), name: qsTr("Push left"), about: qsTr("The next picture pushes the old one out") },
        { kind: 16, group: qsTr("Pushes"), name: qsTr("Push right"), about: qsTr("The next picture pushes the old one out") },
        { kind: 17, group: qsTr("Pushes"), name: qsTr("Push up"), about: qsTr("The next picture pushes the old one out") },
        { kind: 18, group: qsTr("Pushes"), name: qsTr("Push down"), about: qsTr("The next picture pushes the old one out") }
    ]
    // The names after "effect." are those of render/Effects.h. `usual` is how strong it starts, in percent.
    readonly property var effects: [
        { id: "blur", name: qsTr("Blur"), usual: 30, about: qsTr("Makes the whole picture soft") },
        { id: "softEdges", name: qsTr("Soft edges"), usual: 50, about: qsTr("Blurs everything but the middle") },
        { id: "sharpen", name: qsTr("Sharpen"), usual: 40, about: qsTr("Brings out fine detail") },
        { id: "glow", name: qsTr("Glow"), usual: 50, about: qsTr("Bright parts shine into what is around them") },
        { id: "vignette", name: qsTr("Vignette"), usual: 50, about: qsTr("Darkens the corners") },
        { id: "grain", name: qsTr("Film grain"), usual: 30, about: qsTr("Adds the moving grain of film") },
        { id: "fringe", name: qsTr("Colour fringe"), usual: 50, about: qsTr("Splits colours towards the edges, like a cheap lens") },
        { id: "pixelate", name: qsTr("Pixelate"), usual: 40, about: qsTr("Turns the picture into blocks") }
    ]
    function transition(kind) { return transitions.find(t => t.kind === kind) ?? null }
}
