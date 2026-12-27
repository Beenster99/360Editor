# Speed
<!-- also: slow motion slowmo fast smooth interpolation optical flow missing frames timelapse time lapse hyperlapse ramp -->

Make a section play faster, slower, or change speed on the way.

## Change the speed

1. Click the section on the timeline.
2. Open the **Clip** tab on the right.
3. Choose a speed. **2×** is twice as fast, **0.5×** is half as fast. The slider gives everything from 0.1× to 16×.

A clip that you look at on its own has no speed yet. Choose **Add to timeline** first.

The section gets shorter or longer on the timeline, and its block shows the speed. Your footage is not changed: choose **1×** to go back.

## Speed up or slow down on the way

Tick **Speed up or slow down on the way**. You then set a speed for the start and one for the end, and the section moves evenly from one to the other.

To slow down for one moment only:

1. Put the playhead before the moment and choose **Split**. Do the same after it.
2. Give the first section a speed that goes from 1× to 0.25×, the middle one 0.25×, and the last one 0.25× to 1×.

## Make slow motion smooth

Slowed down far enough, a section needs more pictures than were filmed, and looks jerky. 360Editor can make the ones that are missing.

1. Slow the section down.
2. Tick **Make extra frames for slow motion**, below the speed.
3. Export. The preview still shows only the pictures that were filmed, so look at the exported video to judge the result. For a quick try, [split off](12-timeline) a few seconds and export those.

A model on your own computer looks at how everything moves from one picture to the next, and fills in what lies between. The pictures that were filmed stay as they are, and nothing is made where the clip has enough of them. The export takes longer, mostly in the slow parts.

It works best with steady movement: a road, a landscape, another rider. Look closely at spinning wheels, spray, thin wires, and things that pass right in front of the camera. If something wobbles there, use a higher speed, such as 0.5× instead of 0.25×, or clear the tick for that section.

The tick also helps when a clip has a lower frame rate than the finished video, for example 30 in a video of 60.

## What goes along

- Keyframes and tracking stay with their pictures, so the camera moves faster or slower with the section.
- The sound of the clip keeps its pitch. Very fast or very slow sound is rarely nice to hear. Mute it in the **Sound** tab.
- Music keeps its own speed.
- Titles stay with their pictures, but show for as long as you set.

## Good to know

- Slow motion looks smooth when the clip was filmed at a high frame rate. At 0.5×, a clip of 60 frames a second still has 30 different pictures for every second. A clip of 30 has only 15, so it looks less smooth. [Extra frames](15-speed#make-slow-motion-smooth) help.
- Playing 8K footage many times faster is hard work for the computer. The preview may skip pictures then. The exported video does not.
