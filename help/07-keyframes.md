# Moving the camera with keyframes
<!-- also: barrel roll spin flip direction of travel forward road ahead motion blur shutter animate animation camera move ease easing curve pan reframe aspect ratio vertical portrait -->

A keyframe remembers where the view points at one moment. Between two keyframes the view travels from one to the other by itself.

1. Pause where the move should begin and point the view. Choose **Add keyframe**, above the timeline.
2. Go to where the move should end and turn the view. A second keyframe appears by itself.
3. Play it back.

Keyframes are the diamonds in the **Camera** row of the timeline. The blue one is under the playhead.

| To do this | Do this |
| --- | --- |
| Change a keyframe | Click it, then turn the view |
| Move it in time | Drag it left or right |
| Remove it | Click it, then press **Delete** or choose **Remove keyframe** |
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

![The ways to move, with a curve of your own on the right](pictures/moves.jpg)

To make your own, drag the two round handles on the curve. Time runs to the right, and up is closer to the next keyframe, so the view moves fast where the curve is steep. Above the top line it goes past the keyframe and comes back.

**Play it** plays the move. **Use for every move** gives all the moves of this clip the same curve. If the marker is missing, zoom in: it hides when two keyframes are very close.

The view always turns the short way round. To turn further than half a circle, add a keyframe on the way.

## Ready-made moves

They are in the **View** tab, below **Reset view**. Each one adds a few keyframes, which you can change like any others.

| Move | What it does |
| --- | --- |
| **Barrel roll** | Turns the picture over once. It starts at the playhead and goes on top of the moves you have |
| **Full turn** | Looks all the way round once, also from the playhead |
| **Open as planet** | Starts as a tiny planet and flies down to your view |
| **End as planet** | Flies up at the end until all you see is a tiny planet |

Choose **How long it takes** first. **Turn to the left** makes the roll and the turn go the other way. **Undo** takes the whole move off.

## Look where I'm going

A camera on a helmet or a chest points wherever you turn. **Look where I'm going**, in the **View** tab, keeps the view on the way ahead instead. The app watches what goes past on all sides, so it needs no GPS.

1. Trim the clip to the part you want, as the app looks through all of it.
2. Choose **Look where I'm going** and wait for it to finish.
3. Play it. To look a little to one side of the way ahead, turn the view.

It works like [following a subject](09-track): the **Track** tab has **Calmness**, **Turn into keyframes** and **Stop following** for it, and it replaces a subject you followed before. While you stand still the view waits, and turns slowly to where you set off next. A clip without motion data can't be used, and one that hardly moves gives no answer.

## Motion blur

A film camera blurs the picture while it turns, which makes quick moves look smooth. 360 footage has no such blur, because the camera itself did not turn. Add it with **Blur while the view moves**, at the bottom of the **View** tab.

- 50% looks like a film camera. More gives longer streaks, 0% turns it off.
- Only the moves you make are blurred. A view that stands still stays sharp, and so does a cut made with **Jump**.
- While the view [follows a subject](09-track), its turning adds no blur, so the subject stays sharp. After **Turn into keyframes** it is a move like any other.
- Each section of the timeline has its own.

## Ready-made views

**Linear**, **Tiny planet** and the others in the **View** tab set the whole view at once. Each one becomes a keyframe if the clip already has some. [What each looks like](02-look-around#ready-made-views)

## Picture shape

Choose it under the picture: **16:9** to go with ordinary video, **9:16** for phones or **1:1** for a square. The preview takes the same shape. One edit can be [exported in several shapes](06-export#several-shapes-from-one-edit), each with its own framing.

Next: [tracking a subject](09-track)
