# Release notes

## Next version

**Changed**

- The help shows the new window: new pictures of everything, and of the tracks and the **Transitions** and **Effects** panels. All 21 transitions are explained, and there is help for a clip that doesn't show, a track that can't be changed and a panel that is gone

## Version 0.11.0

**New**

- Tracks on the timeline for video, photos, text and sound. Add as many as you like, put them in order by dragging their names, hide them with the eye and lock them with the lock. What lies on a higher track covers what is below it, and the sound below goes on, so a photo or another camera can show while the ride continues. Older versions can't open a project that uses the new tracks
- Cut tool: choose the scissors above the timeline and click a clip where you want to cut it. It works for titles, music and split sound too
- Cut, copy and paste sections, titles, music and sound, from the right-click menu, the **Edit** menu or with Ctrl+X, Ctrl+C and Ctrl+V
- Right-click a clip to change its speed, type its length, or give its block a colour
- Right-click a clip and choose **Remove from the media base** to take it out of the project, with every piece of it on the timeline
- Media base: search it, show only some kinds of media or only what you have not used yet, sort it by name, kind, length or date, and show it as a list or as small or large pictures
- The media base takes more kinds of files, among them .avi, .wmv, .webm, .mts and .bmp, and **Open** and **Import** take clips, photos, music and GPS recordings together
- Arrange the window to suit your work. Drag the name of a panel to the left or right of the picture or of the timeline, or out of the window to a second screen. Drag the edges to make parts bigger or smaller. The new **Window** menu opens and closes panels, has ready-made layouts, keeps your own, and puts everything back
- Libraries on the left, beside the media base: **Transitions** and **Effects**, each with a picture of what it does. Click one, or drag it onto a cut or a clip on the timeline. The effects also have the colour filters. The tabs on the right are still there for fine adjustment
- Sixteen more transitions: wipes in every direction, doors, letterbox and box, slides, pushes and zooms. A project that uses one can't be opened in older versions

**Changed**

- What you open or import goes in the media base only. Before, a single clip went straight on the timeline. Drag it there, or choose **Add to timeline** or its plus
- The plus on a photo puts it on the photo track at the playhead, over the video. Before, it went at the end. Drag it to the video track to put it between two clips
- While you look at a clip on its own, it lies in a slim row above the tracks, so that the timeline shows only what is in your video

**Fixed**

- Following a subject, suggested camera moves and finding people for highlights now run on the graphics card. On an RTX 4090 the first fell back to the slow processor, and the others found nobody. Following is about six times as fast there now. The app still compares the card's answers with the processor's first, and uses the processor when they differ

## Version 0.10.0

From the first test on a PC with an RTX 4090, and the wishes that came with it.

**New**

- Voice tracking for two people: the app tells the two voices apart and turns the view to whoever is speaking, and forwards, backwards or both when nobody does. Choose **Static framing** or **Auto-tracking** for each person. If it has the wrong person somewhere, click that speech on the timeline: it learns from what you say. It takes the place of **Turn to me when I speak**, with fewer steps
- Find highlights: watch each highlight in a big picture before you choose it, then tick the ones you want. They go on the timeline one after the other, each as a clip of its own. Nothing is ticked at first; **Tick all** takes them all
- Right-click anything on the timeline to see what you can do with it: sections, transitions, keyframes, titles, music, chapters, speech and followed subjects
- **Delete** takes away whatever you clicked on the timeline, also sections, transitions and chapters. Before, it removed only titles, music and keyframes
- Split the sound of a clip from its picture. It gets a row of its own on the timeline, where you can move, trim, cut, fade, clean up or delete it apart from the picture
- **Split** also cuts music in two, when you have clicked it
- Remove all keyframes of a section at once, from the menu of a keyframe
- Drag clips and music from the media base onto the timeline, to any place. What comes after moves along to make room
- Zoom out past the end of the video, and park a section there while you work elsewhere. You can leave empty space between sections: the video is black there, and the export window reminds you of it. A project with empty space can't be opened in older versions
- The list on the left is now called **Media base** and holds your music too. Import music together with your clips, and put it under the video with its plus. It stays there when you take it off the timeline
- App settings, for everything that is not about one project: what new projects start with, how exports start, limits for memory, what the graphics card does, the folders where your files go, your accounts, and what this version brings. Choose the two sliders at the top, or **App settings** in the **File** menu

**Changed**

- A sound file that you import or drop on the window goes in the media base, like a clip, and no longer straight under the video. The **Music** button still does both

**Improved**

- Matching colour is much gentler between clips that show different scenes: roads no longer turn orange beside a beach. Clips of one scene still match closely
- The keys for Claude, ElevenLabs and YouTube are together in the app settings. The AI panel leads there

**Fixed**

- Music added while you looked at a single clip didn't show anywhere. Now the timeline comes back and scrolls to it, also when the timeline is too low to show every row
- After the computer's clock was put back, a crash could be reported again and again, and problem reports listed runs in the wrong order
- On some graphics cards, such as an RTX 4090, Suggested moves and Find highlights saw no people or vehicles. The app now checks the card's answers against the processor's and uses the processor when they differ. Highlights looks through your clips once more

## Version 0.9.0

The test version before 1.0. It holds everything in the plan, and also what was meant for 0.5.0.

**New**

- Clean up the sound of a clip: take out wind and keep voices and the engine, or keep only voices. In the **Sound** tab. It runs on your own computer
- Take the noise out of clips filmed in poor light. In the **Effects** tab
- Take your own shadow, or that of the camera's stick, out of a 360 clip: drag a box round it once. In the **Effects** tab
- Transcript: the app writes down what is said in your clips, in English. Click a word to go there, choose words and cut them from the video, and correct what it misheard. It runs on your own computer, after a one-time download of 661 MB
- Captions made from the transcript. They follow every edit, in the look you choose, and can be saved as an .srt subtitle file for YouTube
- Make a thumbnail for YouTube: choose a moment, or one that the app suggests, turn the 360 view to its best angle, add bold words and stronger colours, and save it at 3840 × 2160. Keep your looks as a style for the next video
- Publish to YouTube: write the title, description, tags and chapters, start from your own templates, and see what YouTube would refuse before you upload. You get a folder with the video, thumbnail, captions and details
- Upload to YouTube from the app: private, unlisted, public or on a day you choose, with the thumbnail, captions and playlist. An upload that breaks off carries on where it was, even after you turn the computer off. You need a free key of your own from Google; the help shows how to make it
- Chapters: name the parts of your video on the timeline. They go into the YouTube description by themselves
- Export for YouTube with one click: the size, format and quality that YouTube asks for. The app remembers it for your next video
- Help from AI, if you want it, with a Claude account of your own: say what the video should be and get an ordinary edit, or three to compare; search your clips in words; and have titles, a description, tags and chapters written for the Publish screen. You see the price before you ask, and only small still pictures and text are sent. Everything else works without it. It is in the new **AI** menu
- Voice-over: ElevenLabs reads your words aloud, with a key of your own, and the sound goes on the timeline
- Titles can have a black outline
- Photos: open many 360 photos at once, choose a view, colours and effects for each or the same for all, and export them together as JPEG or PNG, up to 8K. Or save the whole 360 photos with their new colours. A photo can go on the timeline too, with a camera move across it
- Light copies: smaller copies of large clips, made in the background, that play and scrub smoothly. Exports always use your originals. Find them in the Clip tab
- Export queue: line up several videos, from one project or many, and go on editing while they are made
- Export 16:9, 9:16 and 1:1 from one edit at once, and adjust the framing for one shape without changing the others
- Export for another editor: a video of each section with spare frames, titles, music, and a timeline for DaVinci Resolve and Premiere Pro
- Export a 360 video, up to 8K, for headsets and for websites such as YouTube
- Smooth slow motion: **Make extra frames for slow motion**, below the speed, fills in the pictures that were not filmed. It runs on your own computer while you export
- Ready-made camera moves: barrel roll, full turn, and opening or ending as a tiny planet. They become ordinary keyframes
- Look where I'm going: keeps the view on the way ahead, wherever the camera points. It works from the picture, without GPS
- Motion blur for view moves: quick turns look as smooth as from a film camera. It is in the **View** tab, for each section
- Speed, route and elevation over the video, from the recording of a ride (.gpx, .fit or .tcx). 360Editor finds the part of the ride that belongs to each clip. Choose GPS above the timeline
- A much larger help, with pictures: a first video step by step, every button explained, short answers to "how do I…?", what to do when something goes wrong, all keys, and a list of words. Find a topic in the contents or by searching with everyday words, and go back to where you were
- **Help with this**, below the settings, opens the page about what you are doing
- Suggest camera moves: the app looks all the way round your clip for riders, people and animals, and turns the view to them in between looking ahead. The result is ordinary keyframes. It runs on your own computer
- Turn to me when I speak: finds your voice in the clip, also in wind and engine noise, turns the view to you and sweeps back to the road, or to other views you choose, when you stop. The result is ordinary keyframes
- Find highlights: the app looks and listens through your clips for bends, riders, people, animals, speech, sudden sounds and new scenery, and picks the best moments. Keep the ones you like and put them on the timeline in one go. It runs on your own computer
- Cut to the beat: the app hears the beat of your music and marks it on the timeline. Move all cuts to the beat or the bar, make every section equally long, or put keyframes on the beat, each in one click. What you drag holds on to the beat too. It runs on your own computer
- Even out colour across all clips of a project, from any mix of cameras, by choosing the one the others should look like
- HDR clips are recognised and turned into normal colour. For log footage from DJI, Apple, Canon, Fujifilm, Nikon, Panasonic and Sony cameras, choose the profile it was filmed in

- First steps: a small card says what to do next with your first clip, and ticks it off when you have done it. Put it away when you know the way; the **Help** menu brings it back
- Projects with a missing clip can be opened without it. The clip keeps its place, and you can show where it is later, from its card in the list
- After a crash, 360Editor offers to save a report of what went wrong. It is a text file that stays on your computer until you pass it on. **Save a problem report** in the **Help** menu makes one at any time

**Improved**

- Long edits stay quick. With 150 sections on the timeline, a change now shows about 25 times sooner
- The long **Edit** menu is now three: **Edit**, **Add** and **Tools**
- **Delete** removes the title or music you clicked. Before, it only removed keyframes
- Saving asks first when the project was changed somewhere else, such as in a second window
- The export window says which clip can't be opened, instead of waiting for it
- In a small window the buttons at the top no longer run into the menus

**Fixed**

- Opening a 360 clip no longer closes the app when its name or folder has letters from another script, such as Japanese or Greek
- A title that you type or change shows in the picture at once. Before, a new one was an empty box until you moved on, because it fades in

**Known limits**

- Much of this version has not run on a real graphics card or on real ride footage yet
- Extra frames for slow motion show in the exported video, not in the preview
- The transcript reads English only

## Version 0.5.0

Edit a whole video in one place: several clips on a timeline, with transitions, titles, music, effects and subject tracking. This version also holds everything planned for versions 0.3 and 0.4.

**New**

- Projects: start one with New project, choose its picture shape, frame size and frame rate, and find it again under Open recent. It opens where you left off
- Unsaved work is kept in a separate copy while you edit. After a crash or a power cut, 360Editor offers it when you start again
- Several clips in one project: import .osv files and ordinary video together, choose the parts you want and put them on one timeline
- Speed for each section, from 0.1 to 16 times, also speeding up or slowing down on the way. The sound keeps its pitch
- Music under the video, with volume and fades, and a volume for each section
- Titles: type them, drag them into place in the picture, and choose their font, colour, shadow or box
- Drag sections into order, trim, split and remove them. Each has its own view, keyframes, tracking, stabilisation and colour
- Export the whole timeline as one video
- Transitions between sections: dissolve, wipe, and through black or white. Fade in at the start and out at the end
- Choose how the view moves between two keyframes: click the round marker between them. Eight ready-made ways, or draw your own curve
- A new window, laid out like other video editors: menus at the top, the play buttons under the picture, settings in tabs on the right, and a timeline at the bottom with a row each for the video, the camera and tracking
- A timeline that you can zoom
- Every command has a button or a menu entry. The single-letter keys are gone, so a stray key press can't change your edit
- Colour: filters, exposure, contrast, highlights, shadows, temperature, tint and saturation, in a tab of their own
- Match a 360 clip to footage from another camera, so that the two cut together
- Export 10-bit H.265, or ProRes 422 HQ for editing
- Effects for each section: blur, soft edges, sharpen, glow, vignette, film grain, colour fringe and pixelate, in a tab of their own
- Use LUTs (.cube files), and convert D-Log M footage to normal colour
- Track a subject: click a person or an object and the view follows it, also from one lens to the other. If it is lost, pick it again and tracking carries on from there. Turn the result into keyframes to edit it by hand. It runs on your own computer; nothing is sent anywhere

**Improved**

- The join between the lenses is much harder to see: close objects line up, and brightness is evened out. Both can be turned off for a clip
- Exports keep the video on the graphics card until each frame is drawn, to make 8K clips export faster

**Known limits**

- Something very close to the camera, like the hand holding it, can still show a join
- Projects with several clips, or with a curve you drew, can't be opened in version 0.2.0
- The Osmo 360 II's 6K modes have not been checked

## Version 0.2.0

Turn 360 footage into ordinary 4K video: choose the view, move it with keyframes, steady it and export.

**New**

- Export to 4K, 1440p or 1080p video in H.265 or H.264, with sound, using the graphics card
- Keyframes for pan, tilt, roll and field of view, with five ways to travel between them
- Ready-made views: linear, dewarp, ultra wide, tiny planet and crystal ball
- 16:9, 9:16 and 1:1 picture shapes
- Trim the start and end of a clip
- Save your work as a project, with undo and redo
- Stabilisation: remove shake, keep the horizon level, or keep facing one way.
- Faster 8K playback: pictures stay on the graphics card instead of being copied through memory
- The picture keeps time with the sound you hear, also after a pause or a slow moment
- Pause and play respond at once

**Fixed, using real clips from an Osmo 360 II**

- Clips opened looking at the ground instead of straight ahead
- The two lenses did not join in slow-motion clips
- The small .LRF preview files were drawn slightly too small

**Known limits**

- Objects close to the camera can show a visible join
- Exported video is 8-bit
- The Osmo 360 II's 6K modes have not been checked
- Subject tracking is not in this version

## Version 0.1.0

The first version. It opens and plays your footage. It does not edit or export yet.

**New**

- Opens DJI .osv and .lrf clips and joins the two lenses using the calibration stored in the file
- Opens ordinary .mp4 and .mov video, and stitched 360 panoramas
- Drag to look around, with pan, tilt, roll and field of view controls
- Plays with sound, steps frame by frame and scrubs
- Built-in help: press F1

**Known limits**

- Objects close to the camera can show a visible join
- No stabilisation or horizon levelling yet
