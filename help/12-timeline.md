# Putting clips together
<!-- also: delete remove right-click context menu edit cut split join merge clips order sequence drag drop reorder gap space park insert crossfade fade transition dissolve wipe slide push zoom library -->

One project can hold many clips, 360 and ordinary video together. You choose parts of them, put the parts in order on the timeline, and export the whole as one video.

## Bring in clips

The **media base** on the left holds everything you can use in the project: clips, photos and music. Choose **Import** at its top, or drop files on the window. You can choose several files at once.

If the media base is folded away, choose its button at the edge of the window to show it.

To take a clip out of the project, rest the mouse on it and choose the cross. It is there only for clips that are not on the timeline. Your file is not deleted. The same goes for music, which lies below the clips. [More about music](14-sound)

## Choose the parts you want

![A clip on its own, with a part of it marked](pictures/choose-a-part.jpg)

1. Click a clip in the media base. It shows on its own, with a purple bar above the picture.
2. Go to where the part begins and choose **Start here**. Go to where it stops and choose **End here**. Or drag the yellow handles.
3. For a 360 clip, set the view and any keyframes now or later.
4. Choose **Add to timeline**. The part goes at the end. Or drag the clip from the media base to where you want it.

You can then mark another part of the same clip and add that too. **Back to timeline** shows the finished video again. The plus button on a clip in the media base adds it without looking at it first.

## Arrange the timeline

Each block is a section of a clip.

| To do this | Do this |
| --- | --- |
| Go to a section | Click it |
| Put in a clip from the media base | Drag it onto the timeline. The clips move apart to show where it will go |
| Change the order | Drag a section. The white line shows where it will land |
| Put a section out of the way | Drag it past the end. [More](12-timeline#empty-space) |
| Make it shorter or longer | Click it, then drag its yellow handles |
| Cut it in two | Move the playhead to the place and choose **Split** |
| Edit its sound apart from the picture | Click it with the right mouse button and choose **Split the sound from the picture**. [More](14-sound#split-the-sound-from-the-picture) |
| Take it out | Click it and press **Delete**, or choose **Remove**. The clip stays in the media base |
| Everything else | Click it with the right mouse button |

In a small window, **Split**, **Remove** and other buttons show only their pictures. Hold the mouse on one to see what it does. They are in the **Edit** and **Add** menus too.

## Empty space

Zoom out with the minus button above the timeline, or hold **Ctrl** and turn the mouse wheel over it, and you see room after the end of the video. Drag a section or a clip there to put it out of the way while you work on something else. A white outline shows where it will land. The timeline scrolls along when you hold something at its edge.

- On another section, what you drag goes before or after that one. The later ones move along, and nothing is written over.
- In empty space, it stays where you let it go. Close to its neighbour, it joins that one.
- Drag the yellow handle at the end of an empty space to change how long it is. To close it, click it and press **Delete**.

The video is black and silent in an empty space, also in the export, and a section you have put after it is part of the video too. Take it back or remove it before you export. The export window reminds you.

## Right-click and delete

Click anything on the timeline with the right mouse button to see what you can do with it: a section, a transition, a keyframe, a move between keyframes, a title, music, a chapter, speech, or the green bar where the view follows a subject. An empty place offers what you can add.

| Right-click on | Some of what is there |
| --- | --- |
| A section | Split, trim, its settings, the transitions on both sides, move earlier or later, remove |
| An empty space | Close it |
| A keyframe | How the view moves to the next one, remove this one or all of them |
| A title, music or the sound of a clip | Move it to the playhead, or start or end it there, remove. Music and sound can be split too |
| A transition | Change it, use it for every cut, remove |
| A chapter | Rename, begin at the playhead, remove |

To delete something, click it and press **Delete**. That takes away a section, title, piece of music, keyframe, transition or chapter, or ends following a subject. A white or blue edge shows what is chosen. If you have clicked nothing, **Delete** removes the keyframe under the playhead. **Undo** brings everything back, and your files are never deleted.

## Transitions and fades

The **Transitions** panel on the left shows them all. Rest the mouse on one to see it move. There are two ways to use it:

- Click a transition. It goes on the cut nearest the playhead.
- Drag it onto the cut where you want it. The cut lights up.

**Length** at the bottom of the panel makes it quicker or slower, **Every cut** gives all cuts the same one, and **Remove** takes it off.

There is also a round marker on every cut, at the very start and at the very end. Click one to choose what happens there.

| Choice | What you see |
| --- | --- |
| Straight cut | The next section starts at once |
| Dissolve | One picture turns into the other |
| Zoom in, Zoom out | The picture comes closer until the next one shows, or the next one starts close by |
| Wipe, and Wipe left, up or down | The next picture is uncovered from one side |
| Doors, Letterbox, Box | The next picture opens from the middle |
| Slide left, right, up or down | The next picture comes in over the old one |
| Push left, right, up or down | The next picture pushes the old one out |
| Through black, Through white | The picture fades away, and the next one appears |
| Fade in from black, Fade in from white | How the video can start |
| Fade out to black | How the video can end |

![The choices for a cut](pictures/transitions.jpg)

Drag **Length** to make it quicker or slower. A short section gives at most half of itself, and the window says so when that makes the change shorter. **Play it** shows it. **Use for every cut** gives all cuts the same transition.

The light band on the timeline shows how long the change takes. Half of it comes before the cut and half after, so nothing on the timeline moves. The sound changes over with the picture.

All but the fades through black and white show both clips at once. That uses a little of what you filmed outside the trim. If there is nothing left there, the first or last picture stands still for that moment. Trim the clip a little shorter to avoid that.

The same choices are in the **Edit** menu, under **Transition at the nearest cut**.

A project with a transition other than a dissolve, a wipe or a fade can't be opened in version 0.10.0 or older.

## Settings belong to a section

The settings on the right are for the section the playhead is in. Its name is above the tabs. Each section has its own view, keyframes, tracking, stabilisation and colour, so changing one leaves the others alone. The picture shape is the same for the whole video.

Ordinary video has no view to turn. If its shape differs from the finished video, black bars fill the rest.

[Export](06-export) makes one video of everything on the timeline, in order.
