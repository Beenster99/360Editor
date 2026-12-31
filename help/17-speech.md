# Voice tracking: turning to who speaks
<!-- also: voice talk talking helmet microphone face vlog ai two people person passenger interview conversation speaker turn to me -->

The app can listen to a clip and turn the view to whoever is speaking: you, or you and one other person. When nobody speaks it looks forwards, backwards, or both in turn. It works best with a microphone in your helmet, connected to the camera, but also copes with wind and engine noise.

1. Open the **Track** tab. Under **Voice tracking**, choose **Start voice tracking**. What it finds shows in the **Speech** row of the timeline.
2. Show the app where **Person 1** is. See below.
3. If two people talk, choose **Add person 2** and do the same for them.
4. Choose **Add keyframes to timeline**, then play it.

The result is ordinary keyframes, so you can [change, move or remove any of them](07-keyframes). They replace the camera moves this clip had, within its trim. **Undo** takes them all back. After changing a setting here, choose **Add keyframes to timeline** again.

## Where each person is

| Choose | When | Then |
| --- | --- | --- |
| **Static framing** | They stay in the same place as seen from the camera, such as a rider with the camera on the bike | Turn the picture until you see them, zoom as you like, and choose **This is person 1** |
| **Auto-tracking** | They move about, or the camera does | Go to where you first see them, choose **Pick person 1**, and click them in the picture. The app follows them from there to the end |

One person can have a static framing while the other is tracked. With a static framing the view stays on them also when the bike turns or leans.

A tracked person is kept in the middle. To show them larger or smaller, zoom and choose **Show them as large as now**. If the app loses them, go to where you see them again and pick them once more: what was right before stays.

## Who is speaking

With two people, the app compares how the voices sound. If each has a microphone and the camera records them on separate sides, it uses that too. The **Speech** row shows a **1** or a **2** in its own colour. Person 1 is the one who speaks most.

| When | Do this |
| --- | --- |
| Everything is the wrong way round | Choose **Swap the two voices** |
| One stretch has the wrong person | Click it in the **Speech** row and choose the other. The app takes it as an example for all the others |
| It isn't either of you, such as a passer-by | Click it and choose **Leave it out**. With one person, a click is enough |

It is right most of the time, but not always. Voices that are much alike, a voice much quieter than the wind, and a single word are the hardest. When both talk at once, it chooses one. It knows two people at most.

## Fine tuning

Under **When nobody speaks**, tick **Forwards**, **Backwards** or both. The rest is under **More options…**

| To do this | Do this |
| --- | --- |
| Use another view for when nobody speaks | Turn the picture and choose **Add this view for when nobody speaks**. Several views take turns |
| Find quieter speech, or less that isn't speech | Change **Sensitivity** |
| Jump to people instead of sweeping | Choose **Cut** |
| Sweep faster, or turn earlier | Change **A sweep takes** or **Starts before the first word** |
| Stop the view going back and forth | Raise **Ignore pauses shorter than** or **Hold each view at least**. The view stays through a short "yes" from the other person |

## When it goes wrong

If it finds nothing, play the clip and check that you can hear yourself. If the voice is much quieter than the wind, it can't be found.

To see what is said as words, make a [transcript](25-transcript).

All of this happens on your own computer. Nothing is sent anywhere.
