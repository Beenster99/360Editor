# Moving the camera with keyframes

A keyframe remembers where the view points at one moment. Between two keyframes the view travels from one to the other by itself.

1. Pause where the move should begin and point the view. Choose **Add keyframe**, above the timeline.
2. Go to where the move should end and turn the view. A second keyframe appears by itself.
3. Play it back.

Keyframes are the diamonds in the **Camera** row of the timeline. The blue one is under the playhead.

| To do this | Do this |
| --- | --- |
| Change a keyframe | Click it, then turn the view |
| Move it in time | Drag it left or right |
| Remove it | Click it, then choose **Remove keyframe** |
| Go to the one before or after | Choose the arrows beside **Add keyframe** |

Once a clip has a keyframe, turning the view anywhere else makes another one. If you didn't mean to, choose **Undo**.

## How the view travels

Between two keyframes in the **Camera** row is a round marker with a small curve. Click it to choose how that move goes. The button beside the keyframe arrows does the same for the move the playhead is in.

| Choice | What you see |
| --- | --- |
| Smooth | Flows through keyframes and slows down where the move turns or ends |
| Constant speed | The same speed all the way |
| Gentle start | Starts slowly and arrives at full speed |
| Gentle stop | Leaves at full speed and slows down |
| Gentle both | Starts and stops slowly, even in the middle of a longer move |
| Snap | Waits, whips round and settles |
| Overshoot | Goes a little too far and comes back |
| Jump | Stays still, then cuts to the next view |

To make your own, drag the two round handles on the curve. Time runs to the right, and up is closer to the next keyframe, so the view moves fast where the curve is steep. Above the top line it goes past the keyframe and comes back.

**Play it** plays the move. **Use for every move** gives all the moves of this clip the same curve. If the marker is missing, zoom in: it hides when two keyframes are very close.

The view always turns the short way round. To turn further than half a circle, add a keyframe on the way.

## Ready-made views

These are in the **View** tab. **Linear** keeps straight lines straight. **Dewarp** does too, but shows more of the scene, so things near the edges look stretched. **Ultra wide** shows even more and lets lines curve. **Tiny planet** looks down from above, and **Crystal ball** puts the scene inside a ball. Each one becomes a keyframe if the clip already has some, so you can fly from a tiny planet down to a normal view.

## Picture shape

Choose it under the picture: **16:9** to go with ordinary video, **9:16** for phones or **1:1** for a square. The preview takes the same shape.

Next: [trimming and saving](08-projects)
