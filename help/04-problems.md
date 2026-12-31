# When something looks wrong
<!-- also: error broken fix trouble troubleshooting crash not working black missing help report fault -->

Find what you see, then try what it says. If an export stops with a message, look under [when an export fails](06-export#when-an-export-fails).

## Opening clips and projects

**An .osv file won't open.** The message says why. Files copied only part of the way are the usual cause, so try copying the clip from the camera again.

**"A clip has moved."** The project remembers where its clips are, and one is no longer there. Choose **Find the clip** and show where it is now, or **Open without it** to go on with the rest. It happens when a drive has another letter, or a card is not in the computer. [More](08-projects#when-a-clip-is-gone)

**A clip in the media base says "Can't be opened".** Rest the mouse on it to read why. If the file was moved, choose the folder on its card and show where it is now.

**"Replace the newer project?"** The project file was saved somewhere else since you opened it, for example in a second window. Choose **Save as another** if you are not sure which one you want.

**"The copy of your unsaved work can't be written."** The drive that holds your personal folder may be full. Your project is fine, but save it now and then until there is room.

**"This project was saved by a newer version."** Open it with the version that saved it, or a later one.

**Windows warns about an unknown publisher.** The program is not signed yet. Choose **More info**, then **Run anyway**.

## The picture

**Front and back are the wrong way round, or the two halves don't meet.** Turn on **Swap front and back lenses** in the **Clip** tab. Cameras store the two lenses in different orders.

**There is a visible join between the lenses.** Check that the corrections described under [the join between the lenses](10-join) are on. Something very close, like the hand holding the camera, can still show it.

**The horizon tilts with the camera.** Turn on **Keep the horizon level** in the **Steady** tab. If it is already on and the picture leans or swings the wrong way, turn off everything in that tab and report it.

**The settings for steadying are grey.** "This clip has no motion data" means that the file doesn't say how the camera moved. Joined panoramas and ordinary video never do.

**The picture is grey and flat.** The clip was filmed in a log profile. Choose which one under **Filmed in**, in the **Colour** tab. If colours are harsh instead, a profile and a LUT may both be converting it. [More](11-colour#hdr-and-log-footage)

**There are black bars.** An ordinary video has another shape than your project. Choose the [picture shape](07-keyframes#picture-shape) that most of your clips have.

**The view moves when I don't want it to.** The clip has keyframes: they are the diamonds in the **Camera** row. Remove the ones you don't need. A green bar means that the view follows a subject. **Stop following** in the **Track** tab ends that.

**A clip, photo or title doesn't show.** Its [track](12-timeline#tracks) may be hidden: click the eye beside its name. Or something on a higher track covers it. Drag that track down.

**Nothing on a track can be changed.** The track is locked. Click the lock beside its name.

**A panel is gone.** Open it from the **Window** menu. **Reset the layout** in the same menu puts everything back where it was at first. A narrow strip of buttons at the edge means that the side is folded: click one.

## Playing

**A clip plays unevenly.** Make a [light copy](03-playback#light-copies) of it in the **Clip** tab. If that doesn't help, play the clip for a moment and look at **Show technical details** in the same tab. It should say *Pictures stay on the graphics card*. If it says they are copied through memory, connect the screen to the main graphics card and update its driver.

**Light copies are not being made.** They wait while you play, track or export. If there is a message in the **Clip** tab, it says what is wrong. Most often the drive is full: choose **Folder…** to put them on another one.

**There is no sound.** Check the speaker under the picture. Then look in the **Sound** tab: **Mute** may be on for this section. Some clips are recorded without sound.

**The clip I opened is not on the timeline.** Everything you open or import waits in the media base on the left. Drag it onto the timeline, or choose its plus.

**Something is missing from the media base.** Above the list it may say, for example, "3 of 12": then a search or the funnel hides the rest. Choose **Show all**.

**I can't see the music I added.** It is in the media base on the left. If it is not marked **used**, choose its plus to put it under the video. If it is, click it to go to its block, on an audio track at the bottom of the timeline.

**A music block is grey.** The file can't be found. Put it back where it was, or remove the block and add the file again. In the media base it says "Can't be opened".

## Tracking and suggestions

**The view follows the wrong thing, or loses it.** Go to that moment and choose **Pick again from here**. A box round the subject works better than a click when there is much going on. [More](09-track#when-it-goes-wrong)

**It is very slow.** If the panel says that the graphics card could not be used, update its driver.

**"The files … are missing. Extract the whole zip again."** The program was started without the files beside it. Extract the zip to a new folder and start it there.

## A button is grey

| Button | What it needs |
| --- | --- |
| **Music** | Something on the timeline |
| **Export** | Something on the timeline, and every clip on it can be opened |
| **Split** | The playhead inside a section, not right at its edge |
| **Save** | Something that is not saved yet |
| **Remove shake** | A clip with motion data, and **Keep facing one way** off |
| **Add keyframes to timeline**, under **Voice tracking** | Show where each person is first |

## Reporting a problem

Choose **Save a problem report** in the **Help** menu and choose a place for the file. Pass it on together with what you did just before. If the fault is about one clip, open that clip first, so that the report says how it was read.

The report is a text file. It holds what 360Editor wrote down in its last six runs: the version, your graphics card, the names and folders of your clips and projects, messages, and where the program was if it crashed. It holds none of your footage and no passwords or keys. Nothing is ever sent by itself: the file stays on your computer until you pass it on, and you can read it first.

After a crash, 360Editor offers to save the report the next time you start.
