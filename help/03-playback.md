# Playing and finding a moment
<!-- also: preview scrub lag stutter slow choppy proxy proxies lrf playhead light copy copies smooth optimise performance -->

The buttons under the picture play, go one frame back or forward, and go to the start or end. **Space** plays and pauses too, and the left and right arrow keys go one frame at a time. **Home** and **End** go to the start and the end.

The speaker and its slider set how loud you hear the video. They don't change the exported one: for that, see [music and sound](14-sound).

## The timeline

Click or drag along the ruler to move the red playhead.

| To do this | Do this |
| --- | --- |
| See more detail | Choose the plus button above the timeline, or hold **Ctrl** and turn the mouse wheel over it |
| Move along when zoomed in | Turn the mouse wheel over the timeline, or drag the bar below it |
| See everything again | Choose **Fit the whole timeline**, the last button on the right |

While you drag the playhead, the picture jumps between keyframes so that it keeps up. When you let go you get the exact frame.

On Windows the pictures stay on the graphics card from decoding to screen, which is what lets 8K clips play at full speed. The picture keeps time with the sound you hear.

## Light copies

If large clips play unevenly, or the picture lags behind when you drag the playhead, let 360Editor make light copies of them. A light copy has half the width and height of the clip, so there is only a quarter as much to decode. It looks a little softer in the preview. **Exports always use your original clips**, so the finished video is just as sharp.

1. Open the **Clip** tab and find **Light copies**.
2. Choose **Make a light copy**. With several large clips the button makes all of them.
3. Go on editing. The copies are made in the background and wait while you play, track, or export. The picture changes over to each copy when it is ready.

Copies are offered for clips of 4K and up. **Make light copies** in the **Playback** menu does the same.

| To do this | Do this |
| --- | --- |
| See the full quality again | Clear the tick at **Play from light copies** |
| Have copies made without asking | Tick **Make them for every large clip** |
| Keep them on another drive | Choose **Folder…**. Copies made before stay where they are and are still used |
| Get the space back | Choose **Delete all…**. It deletes the light copies of all projects, and never your clips |

The panel says about how much space the copies will take. A copy belongs to the clip and not to the project, so other projects use it too, and it is still found when you move the clip to another folder.

## The camera's own preview file

DJI cameras save a small .LRF file beside each clip. If it is still in the same folder, you can turn on **Play the small preview file (.LRF)** in the **Clip** tab. It is there at once, but much less sharp than a light copy. Turn it off to see full quality. When a clip plays from a light copy, this choice is hidden.
