# Effects
<!-- also: blur vignette grain glow sharpen filter noise noisy grainy dark night denoise clean shadow stick selfie erase remove -->

The **Effects** panel on the left shows what each effect does, and the [colour filters](11-colour) too. Click one to put it on the section at the playhead, or drag it onto any clip on the timeline. Click it again to take it off. **Adjust the strength** leads to its slider.

![The Transitions and Effects panels](pictures/libraries.jpg)

The same effects, with their sliders, are in the **Effects** tab of the inspector on the right.

You can use several together. Each section of the timeline has its own, the export matches the preview, and **Undo** takes any change back.

| Effect | What it does |
| --- | --- |
| **Blur** | Makes the whole picture soft, for example behind a title. |
| **Soft edges** | Blurs everything but the middle, so that people look there. |
| **Sharpen** | Brings out fine detail. A little is enough. Too much makes hard outlines and noise stand out. |
| **Glow** | Bright parts shine into what is around them. |
| **Vignette** | Darkens the corners. |
| **Film grain** | Adds the moving grain of film. |
| **Colour fringe** | Splits colours towards the edges, like a cheap lens. |
| **Pixelate** | Turns the picture into blocks. |

**Remove all effects** takes them all off at once.

## Take out picture noise

Clips filmed in poor light are often grainy: the dark parts swarm with coloured dots. Under **Clean up**, in the **Effects** tab, move **Take out picture noise** up until they are gone. Try 50% first.

- It compares each picture with the ones before, so things keep their detail. The first moment after a cut is a little softer than the rest.
- Too much makes grass, gravel and cloth look smooth. Move it back down until they look right.
- It is real work for the graphics card. If playback starts to stutter, turn it on last, just before you export.
- It comes before the effects, so **Sharpen** and **Film grain** do as they should.

## Take out a shadow

In sunshine a 360 camera also films the shadow of whoever carries it, or of its stick. It can be lightened until it is gone:

1. Stop where the shadow lies on plain ground, and turn the view to it.
2. In the **Effects** tab, under **Clean up**, click **Take out a shadow**.
3. Drag a box round the whole shadow, not much larger than it is.

You need to do this only once for most clips. The sun stays where it is, so the app knows where to look when the camera turns, and it finds the shape again in every picture. Under a cloud it does nothing.

- If the shadow comes back later in the clip, for example on a slope, stop there and choose **Mark it here too**. Between two marks the box moves from one to the other.
- It works best on a road, sand or short grass. Where the shadow falls on a hedge, a wall or a dark patch, some of it stays, or all of it.
- **How much of the shadow** goes: a little of it often looks more natural than none. **Leave the shadow in** takes the marks away.
- This is for 360 clips only.

## Good to know

- Titles stay sharp: effects change the video under them.
- To change only part of a section, cut it in two at the playhead first, then add the effect to one of the parts.
- Film grain makes a video harder to compress. If the export looks blocky, choose a higher quality.
- Black and white and other colour looks are in the **Colour** tab. Slow motion and fast motion are in the **Clip** tab.
