# How 360Editor is put together

C++20, Qt 6.8 Quick, FFmpeg. Everything heavy happens in a few small libraries; the QML on top only shows state.

| Folder | What it holds | May use |
| --- | --- | --- |
| `src/media` | Files: probing, decoding (`ClipReader`), lens calibration (`SphereModel`), stabilisation (`Stabilizer`). No Qt. | FFmpeg, OpenOSV |
| `src/render` | The one renderer: `view.frag`, the numbers it needs (`ViewUniforms`), the preview item (`SphereView`) | `media`, Qt Quick |
| `src/titles` | `Title`: words over the picture, drawn into an `Overlay` | Qt Gui, `render/Overlay.h` |
| `src/gps` | `GpsTrack` (a ride from a file), `ClipClock` (when a clip was filmed), `Gauges`, drawn into `Overlay`s, and `GpsOverlay` (what the person sees) | `project`, `render/Overlay.h` |
| `src/color` | Looks: `.cube` files, adjustments, filters and matching, boiled down to one table (`bakeLook`); `Colors`, which keeps them in the project | `Project`, `render` |
| `src/project` | The edit: camera moves (`CameraTrack`), the project file (`ProjectState`), what is known about each clip (`Library`), and `Project`, which links them to the player with undo | `Player`, `render` |
| `src/track` | Tracking: `SphereWindow` (a flat picture cut from both lenses), `SubjectModel` (SAM 2.1), `SubjectTracker` (follows one subject), `Tracker` (what the person sees) | `project`, ONNX Runtime |
| `src/speech` | `SpeechFinder` (where someone speaks), `VoicePrint` (how each moment of speech sounds), `Speakers` (which of two people it is), `Director` (which view when, as keyframes), `VoiceSwitch` (what the person sees) | `project`, FFmpeg, ONNX Runtime |
| `src/clean` | `SoundCleaner`: takes wind, or everything but voices, out of a clip's sound (`WindFilter`, DPDFNet). No Qt | FFmpeg, ONNX Runtime |
| `src/words` | `SpeechReader` (Parakeet: sound to timed words), `Words` (captions, cuts, .srt; plain maths), `ReaderFiles` (downloads the model), `Transcript` (what the person sees) | `speech`, `project`, Qt Network |
| `src/highlights` | `Scout` (goes through a clip and writes down what happens when), `Picker` (the best moments), `Highlights` (what the person sees) | `reframe`, `speech` |
| `src/beat` | `BeatFinder` (beats and bars of a sound file), `BeatFit` (which cut and keyframe goes where), `Rhythm` (what the person sees) | `project`, FFmpeg, ONNX Runtime |
| `src/reframe` | `ThingFinder` (D-FINE), `Lookout` (who is where, from look to look), `Chooser` (what to show when), `AutoReframe` (what the person sees); `Travel` (which way the camera goes) and `TravelView` | `speech`, `track`'s window, ONNX Runtime |
| `src/slow` | `ExtraFrames`: RIFE, which finds where things move between two frames | `render/InBetween.h`, ONNX Runtime |
| `src/export` | `ExportJob` (one export, on its own thread), `FrameRenderer` (draws without a window), `VideoWriter` (encodes), `Exporter` and its dialog; `PhotoJob`, `PhotoExporter` and theirs, for photos | everything but `project`, `track` and `app` |
| `src/thumbnail` | `StillPainter` (one moment of a clip as an image), `FrameScore` (which moments look good), `ThumbnailMaker` (what the person sees) | `project`, `export` |
| `src/publish` | `Details` (what YouTube allows, plain sums), `Publisher` (what the person sees, and the folder with everything in it) | `project`, `export`, `thumbnail`, `words`, `youtube` |
| `src/assistant` | What an AI service helps with, using the person's key: `KeyStore`, `Claude` (one question and its answer), `Account` (key, model, cost), `Looker` (small pictures), `Briefing` (the project in words), `EditPlan` (an answer as an edit), and what the person sees: `WordEdit`, `SceneSearch`, `Writer`, `Voice` | `project`, `thumbnail`, `publish`, `words`, `keys`, Qt Network |
| `src/youtube` | `YouTubeAccount` (signing in with the person's own key), `Uploader` (the list of uploads, which survives a restart), and its dialog | `keys`, Qt Network |
| `src/keys` | `KeyStore`: secrets, in Windows' Credential Manager | |
| `src/settings` | `AppSettings` (what the person chose for the whole program), `Machine` (what this computer has), and the window for them | |
| `src/light` | `makeLightCopy` (one copy, on its own thread), `LightCopies` (which clips have one, and what the person sees) | `project`, `export`'s `VideoWriter` |
| `src/app` | `Player` (clock, sound) with its `DecodeThread`, `Session` (creates the parts and connects them; the app and the tests share it), `Help`, `Journal`, `FirstSteps`, and the window in `qml` | everything |
| `third_party/openosv` | Vendored parser and lens maths. Its README lists local changes. | |
| `help`, `packaging` | Help pages (compiled in), release notes, licences, `package.ps1` | |

## Rules that keep the pieces compatible

- **Axes.** Body: +X right, +Y forward, +Z up. Lens: +x image right, +y image down, +z out of the glass.
- **Pictures** are always NV12 or P010, with one `Picture` per lens. `SphereModel::lens[i]` describes `FrameSet::picture[i]`.
- **Where pictures live.** `ClipReader` gives pictures in system memory unless `ReaderOptions::keepOnCard` is set, as the
  player does. Then they are shared Direct3D textures (`GpuPool`) and `PictureTextures` loads them for `view.frag`.
  `Picture::plane()` works either way, but is slow for a picture on the card.
- **Sound leads.** `PlayClock` follows what the speakers are playing. Each sample has a fixed place in the clip (`SoundQueue`).
- **Time** is seconds from the start of the clip, as `double`, also in every section. Only names that say so (`Project::now`, `goTo`, `length`) count along the timeline. A frame is found by its time, never by counting.
- **One renderer.** Export must draw with `view.frag` and `makeUniforms`, so it matches the preview.
- **Original files are read only.** Never write beside them without asking.
- **Edits live in `Project`.** Change them only through it, so that they undo and save. Export asks for `Project::jobs()`, copies of every section safe on any thread, and `shape`.
- **Settings of other features** belong to a section. They go in with `project.setSetting("name", value)` and come back with `project.setting("name")`. They are saved and undone for free.
- **Settings of the program**, which hold for every project, are in `AppSettings`. It only keeps them: `Session::useSettings` hands them on, so no other module knows of it. Add the window's part in `AppSettingsDialog.qml`. Keys stay in `src/keys`.
- **`CameraPose::wide`** runs from 0 (straight lines) through 1 (stereographic) to 2 (crystal ball). Get the zoom from `halfHeight`, not from `tan(fov / 2)`.
- **LGPL only.** Never ship a GPL FFmpeg (no x264 or x265). Encode with the graphics card or Media Foundation.
- **The window.** `Main.qml` only names the parts: `EditorMenu`, the picture with `Transport`, `Timeline`, and the panels, such as `MediaPanel` and `Inspector`. `Workspace` places them.
  A new panel is a `DockPanel` there with a name that never changes, and its usual place in `Workspace.usual`; the menu, tabs, dragging and folding follow. It must work at any size from its `least` width up,
  in another window too, so never ask for the width of the main window. To bring one in sight call `Workspace.show(name)`; for settings, `window.showSettings`. A new kind of
  setting is a tab in `Inspector.qml`, which also names its help page. A new kind of thing in time is a row in `Timeline.qml`, placed with `xOf(seconds)`.
  Give it a property `thing`, a kind and an index, and a list of commands under that kind in `TimelineMenu.qml`: that is its right-click menu. What Delete takes away is there too, and the cut tool (`cutting`).
  What can be done to a section, title or piece of music alike (cut in two, copy, paste, length, colour, out of the media base) is in `ProjectClip.cpp`, by the name of its kind and its index. A colour is kept as `label`, an id from `Theme.labels`.
  Use `IconButton`, `PushButton`, `SlimSlider` and `Tick` instead of the plain controls. Every command needs something to click; add a key only if every editor has it.
- **Words on screen** are plain and short. New features add to a page in `help/` and to `help/20-window.md`, and a line in `packaging/RELEASE_NOTES.md`.

## Libraries

`Library.qml` lists the transitions and effects; `TransitionLibrary` and `EffectLibrary` show them as panels. Something dragged from there reaches the timeline through `carryOver` like a clip does, and
`LibraryDrop` decides which cut or section it lands on. The pictures of the effects and filters in `src/app/library` are drawn by the program itself: after a change, run
`build/tests/library_pictures landscape.osv src/app/library`. Those that are there come from a panorama of Poly Haven (alps_field, CC0).

## Several clips

`ProjectState` has two lists of `Section`: `media`, the clips to choose from, and `sections`, the timeline. Both hold the same thing, a
clip with its trim, camera, tracking, stabilisation and settings, so adding to the timeline is a copy. The person is always in one place: a section, or a
clip on its own (`previewing`). `Project::here()` is that place, and everything in the inspector reads and changes it. The playhead decides the section.

A gap on the timeline is a section too, of `kEmptyClip`: not a file, but a clip that `ClipReader` makes up, black and silent. So sections always lie end to end, and
playing, transitions and export know nothing of gaps. `isEmpty(section)` tells; skip those wherever you go through the sections for what is in them. `Project::editAll` joins
gaps that meet and drops one at the end (`arrange`). `Project::landing` decides where something dragged will land. A project with a gap is written as format 4.

`Player` knows one clip at a time and counts in clip time. `Project` tells it which part to play and which comes next (`setCourse`).
`DecodeThread` opens the next part two seconds early with its own reader and runs on into it; when its first picture is due, `Player::crossed`
moves the project on. The clip before stays open too, so two are held in memory.

`Exporter` gets the sections as a list of `ExportPart`. The sound is one line across all of them (`SoundLine`), so rounding at the cuts never adds up.

How a section takes over from the one before is its `entrance` (`src/render/Blend.h`). The change is centred on the cut and moves nothing:
`Project::joint()` says how long it can be, `mixAt()` how the pictures mix at a moment and where each lies (`Place`), `soundAt()` how loud each sound is. All but the fades (`showsBoth`)
need both clips at once, so `DecodeThread` reads a second one alongside (`Frame::beside`), and `PartReader` does the same for export.
Both draw through `LayerPair`, so the preview is what you get. A new kind goes at the end of `Blend`, with a name for projects, a case in `mixAt` and
a line in `Library.qml`; the small pictures move by `mixAt` too. A project with one after `Wipe` is written as format 5. Sounds are separate lines that `SoundQueue` and `SoundMixer` add together.

### Tracks

`ProjectState::tracks` lists the rows from the top down, those for sound last (`Tracks.h`). A section, title or `Music` names its track by id: `Section::onTrack` (`Section::track`
is the camera's), `Title::track`, `Music::track`. The main track always exists. Its sections come first in `sections` and lie end to end, as above; `mainCount()` says how many they are.
The sections on other tracks follow, sorted by track and time, and each has its own start, `Section::at`. So the section before another in the list is its neighbour only on the main track.
`Project::arrange`, part of every `editAll`, keeps all that true: it sorts, moves clips apart that would lie over each other, and fills up the main track with a gap where another track lasts longer.

What is seen is `Project::shots()`, worked out from the tracks: a row of `Showing`s, end to end, each a part of one section. A covered section has several or none. Playing (`setCourse`), export,
transitions, thumbnails and GPS know only the shots. The sound of covered parts goes on as extra `Music` with the link -1 (`m_under`). With only the main track in use, shots and sections are the same.
The person can still be in a section that doesn't show (`goToSection`): then `shot()` is -1 and `covered()` is true, and playing goes back to the video.
A title under a video track gets the times when it can't be seen (`Title::covered`, from `titlesShown`).

A locked track is guarded in one place: `editAll` puts everything back when something on one has changed, and sends `refused`. So a new command needs no check of its own, unless it makes
two edits one after the other. `m_evenLocked` lets through what is no change to the edit, such as a clip that was found again.

A project with anything on a track that older versions lack is written as format 5. `test_tracks` covers the project, `test_track_rows` the window; in `Timeline.qml`, `placeOf(track)` says where a row lies.

A project with several clips is written as format 3. One clip used once is still written as 1 or 2, which older versions can open.
`test_timeline` measures the pauses at the cuts.

How the view moves from one keyframe to the next is an `Ease`, kept on the keyframe that starts the move. `Ease::Curve` is the person's own
`MoveCurve`: two handles of a cubic Bezier, which may go past the ends. A project that uses one is written as format 3, because older versions
would lose it. Change moves with `Project::setMove`.

`ProjectState::output` is what the finished video should be: shape, size and frame rate. `Exporter` starts from it and may differ for one export.
`ProjectState::place` is where the person was at the last save. It never counts as a change. `Project::create` makes a project without clips;
the first clips imported into it keep its settings and its file. `Recent` lists the last projects, in the program's own settings.
`Recovery` writes unsaved work to a copy in the program's data folder a few seconds after a change, never to the person's own file, and offers it
after a run that ended badly. A lock file tells it which copies belong to windows that are still open.

The lists that QML reads from `Project` (`sections`, `titles`, `keyTimes` and so on) are kept and have signals of their own, sent only when a list is
different (`renewLists`). In QML, put such a list in a property of the panel and index that: `project.sections[i]` reads the whole list each time, which
made long edits slow. `test_stress ... --large` prints how long a change takes with 150 sections.

A clip that is gone keeps its place in an open project. `Project::openWithout` and `findClip` deal with it, and `unreadableClip` names it for the export.

`Journal` writes down each run in the program's data folder, and after a crash where it was: a file and a place in it for each step of the stack. Nothing
is sent; the person can save it as a report. The Windows build keeps `360Editor-v….pdb` as the artifact `symbols`: `llvm-symbolizer --obj=360Editor-v….exe
--relative-address 0x…`, with the .pdb beside it, turns a place into a line. Never put keys, sign-ins or what somebody typed into a message or a `Journal::note`.

`FirstSteps` is the card for someone's first video. The app begins it; tests that don't are left alone by it.

## Titles

`ProjectState::titles` are in timeline time. `src/titles` draws one as a picture with a place in the frame (`Overlay`), on the processor and laid
out in a picture 1000 high or wide, so that lines break alike at every size. `OverlayPainter` puts overlays on top of the finished mix, in the
preview (`Session::showTitles`, which shows the chosen title without its fades while paused) and in the export (`ExportSettings::overlays`). `Project::carryTitles` keeps a title with its picture when sections
move; it finds them again by `Section::id`, which is not saved.

## GPS gauges

`ProjectState::gps` has the files and the looks, one for the whole project. `GpsOverlay` finds the ride for each section and makes a `GaugeSet` of
`RidePart`s in timeline time, which draws for the preview (`Session::showTitles`) and, as a copy, for the export. A gauge is laid out 100 high and drawn
again only when its `keyOf` changes, because pictures of a 4K frame are not cheap.

The hard part is the clock. A camera's file name has local time, and the creation time inside the file may be local time again or UTC. `readClock`
compares the two; where they are the same nobody knows the zone, and `startOf` looks for one that puts the clip inside a ride, near where that ride was.
Once the person lines a clip up, its setting `gps.start` holds when it began in UTC, the same in all its sections. `gps.hide` leaves a section out.

## Music and sound levels

`ProjectState::sounds` lists the sound files to choose from; `editAll` adds whatever comes into `music`. Only how long
they are is read (`SoundLibrary::brief`) until they are on the timeline.

`ProjectState::music` is in timeline time. `SoundLibrary` reads each file whole (`SoundFile`), so any moment of it can be mixed at once.
`Project::soundBed()` gives a function that adds all music to a stretch of the timeline; `Player` calls it for the next 0.4 s while playing, and
the export's `SoundMixer` for each piece it hands to the encoder. A section's volume is the settings `volume` and `muted`: `Player::moveSound` applies it
late, so that a slider is heard at once, and `SectionSound` in the export.

### Sound split from its picture

`Project::splitSound` puts a section's sound in `ProjectState::music` as a `Music` with a `link`, and gives the section the same number as its setting
`soundLink`, which silences it (`volumeOf`). So it is mixed, undone, chosen and exported as music is. Cutting either of the two copies the number;
`joinSound` takes away the number and all pieces that have it. A project with split sound is written as format 4, because older versions would play it twice.

`SoundLibrary` reads only the part of the clip that is needed and some more on both sides, cleans it up and gives it its pace, and reads again when an
end is drawn out further. `Music::from` is in watched time (see Speed), with the pace that the section had when it was split. `Music::start` can lie before the
video, where the picture was trimmed. `Project::carryAlong` keeps the sound as far from its section as it was, and `cutOut` takes the same moments out of both.

## Cleaning up sound

The settings `clean.wind` and `clean.others` belong to a section. `SoundCleaner` works on the clip's own sound before anything else happens to it, for playing (`DecodeThread::hear`)
and for the export (`SoundMixer::add`), on a thread of its own. What comes out is as long as what went in, but up to `kDelay` later, so whoever reads the
clip has to read that much past the end.

A model (DPDFNet 2, `voice.onnx`, from `tools/get_tracker.py`) splits the sound into voices and the rest. Only the rest is changed: `WindFilter` takes out
the smear that is strongest at the bottom and leaves the narrow peaks of an engine. Then both are added up again, so voices are never filtered.
Real wind recordings mixed with voices, equally loud: the voice stood 8 dB above the rest after taking out wind and 14 dB with only voices. On a 2.6 GHz server
processor the model takes 0.4 of the sound's own time for each microphone. No recording from a helmet has been tried.

## Speed

A section's `Speed` is one number for its start and one for its end. `Pace` turns the clip's own time into *watched time*, which is the same at the
start of the section, and back. Positions, trims, keyframes and tracking stay in clip time; lengths on the timeline, transitions, titles and music are in
watched time. `Project::onTimeline` and `inClip` convert for the window. The decoder gives every frame its watched time (`Frame::watched`) and leaves out
those that would show for less than 1/75 s. `SoundPacer` stretches the sound to match, for playing and export.

## Frames for slow motion

With the setting `extraFrames`, the export makes frames where it needs more than the clip has. `PartReader` then takes the last frame before the moment
and hands the next one along as `Layer::between`. `BetweenPass` draws both through the camera of that moment, each with its own stabilisation, so that
neither view moves nor shake are left to guess. Small copies (about 1024 x 576) go to a `MotionFinder`, which answers with how far each pixel moved and
which frame to take it from; `between.frag` bends the full-size pictures by that. Effects come after it. A moment on a real frame shows that frame.

The only `MotionFinder` is `ExtraFrames`: RIFE 4.26 through DirectML, or the processor if that fails. `tools/export_between.py` writes the network out
without its last step, the bending, which is ours. The preview never does this. `test_slow` leaves out real frames and compares.

## Osmo 360 II

The owner's camera is an Osmo 360 II. Checked on two real 8K clips (24 and 60 fps): schema name `dvtm_OQ102.proto`, Avata 360
field layout, front lens in the first video track. The calibration measures both lenses from the front lens, not from the body;
`readDjiSphereModel` turns that into our body axes. OpenOSV sees such a clip as an Avata 360,
and its `AttitudeTrack` applies that drone's `productMount()`; `Stabilizer::load` takes it off again. Every mode shows
the whole lens picture, only smaller: scale 1 at 3840, 0.5 at 1920 (slow motion), 0.25 in the .LRF, each checked on a real clip. The focal length in the clip
header is 17% off in slow motion, so only the calibration is used. 6K modes have not been checked.

## Stabilisation

`Stabilizer` reads a clip's motion once and never changes, so threads can share it. For each picture,
pass `stabilizer->bodyFromView(frame.time, settings)` to `makeUniforms`. `Project::jobs()` gives an export each section's
stabilizer (may be null) and settings, and `Project` saves and undoes the settings. The view angles are relative to the stabilised view.

## Tracking

`SubjectTracker` keeps a window of 512 x 512 pixels pointed at where the subject should be, drawn from both lenses, so the join
between them doesn't matter. The model outlines the subject in it, and the outline becomes a direction. It works in a world that
stands still while the camera turns, and stores directions in body axes, so a path survives changes to the stabilisation.

A click usually means a whole person, but the model is often sure only of their shirt. `start` therefore asks again with a box round
each of its answers, largest first, and takes the first it is then sure of.

The path is `ProjectState::follow`. `FollowCamera` turns it into a view: pan and tilt from the subject, the rest from the keyframes.
`Project::jobs()` hands export the same thing. A project with a followed subject is written as format 2.

The model is SAM 2.1 small, split into four ONNX files by `tools/export_tracker.py`, at half the usual picture size: four times
quicker, and the window is already close in. Make the files once, before building: they are too big for the repository.

```
pip install -r tools/tracker-requirements.txt
python tools/get_tracker.py tracker
```

Windows runs it with DirectML on any graphics card and falls back to the processor. The app looks in `tracker` beside the program, or in
`E360_TRACKER_DIR`. `360Editor-v… clip.osv --track-test report.txt --at 20,0` follows what is 20 degrees right of the front and reports the speed.

## Turning to the speaker

`findSpeech` runs Silero VAD, a small model compiled into the program, on every microphone in the clip, on the processor. It skips the
pictures. A filter first takes out rumble below 150 Hz, and loudness is evened out. The answer is one number for each tenth of a second,
kept in the section's setting `speech.heard`, so changing the sensitivity needs no new listening.

`planShots` turns stretches of speech into shots, and `directShots` turns shots into keyframes. The speaker rides on the camera, so that view keeps its
direction in body axes, with a keyframe wherever the steadied view drifts more than 2 degrees off it. Views for silences are poses in the steadied view.
`Project::setTrack` puts all keyframes in as one change.

With a second person, `findVoices` reads the sound once more and gives each moment of speech, every half second, to CAM++ (`speakers.onnx`, from
`tools/get_tracker.py`). Its 192 numbers are boiled down to 16 bytes and kept in `speech.voices`, with how much louder the first microphone is than the
second. `tellApart` is plain maths on that: two groups, then the likeliest order of speakers. What the person corrects (`speech.marks`) is kept to the letter
and is an example for the rest, so nothing is listened to again. Each `Speech` then has a `who`, and `planShots` shares the time out between them.
In 18 made-up two-minute conversations between two people of the same sex, with noise from 5 dB softer to 5 dB louder than the voices, 88 to 100% of the
speech it heard went to the right one. Real recordings have not been tried. One person's voice can look like two that are much alike, so above
`kSameVoice` the window asks to check. `Tracker::pickFor` follows someone for voice tracking; the path goes to `VoiceSwitch::setPath`, not to the view.

`360Editor-v… clip.osv --speech-test report.txt` writes down where it hears speech, at three sensitivities, and who speaks if there were two. In mixes of recorded voices with wind and engine
noise it found nearly every sentence down to noise 5 dB louder than the voice, and few at 10 dB. No recording from a helmet microphone has been tried.

## Transcript and captions

`readSpeech` finds speech with `findSpeechEach`, then gives each stretch to `SpeechReader`, from the microphone that hears it best. The model is
NVIDIA's Parakeet TDT 0.6B v2 in 8 bits, on the processor. We chose it over Whisper: in wind and engine noise 5 dB louder than the voice it got 4 words
in 100 wrong, Whisper small 15 and Whisper base 21. After a pause it sometimes leaves out a whole sentence, so stretches are kept apart, and speech that no
word lies in is read again by itself.

The words of a clip are the setting `words.said` of all its sections, in clip time. Text, captions and cuts are worked out from the sections as they
are, so nothing needs updating after an edit. `Project::cutOut` takes a stretch of the timeline out. Captions become `Title`s only when drawn
(`Transcript::captionTitles`), under the person's own titles; their look is `ProjectState::captions`.

The model's 661 MB are not in the zip. `ReaderFiles` downloads them when the person asks, checks them, and keeps them in the program's data
folder for all versions. Besides uploads, this is the only thing in the program that uses the network. For the tests, or a computer without internet:

```
python tools/get_speech_reader.py speech-reader
E360_WORDS_DIR=$PWD/speech-reader ctest --test-dir build -R words
```

`360Editor-v… clip.osv --subtitles out.srt` writes down what is said without opening a window.

## Suggesting camera moves

`AutoReframe` reads the clip once, from the .LRF where there is one, and looks at two pictures of each second. `Lookout::look` cuts six level windows
out of the sphere, `ThingFinder` finds people, two-wheelers, vehicles and animals in them, and `Lookout::add` joins what it finds from look to look into
`Subject`s, in body axes. What was seen stays in memory until another clip is looked through; it is not saved. `carrier` recognises the person who
carries the camera: large, there most of the time and always in the same place, or where the speech panel was told they are.

`chooseShots` picks what to show, plain maths that is quick enough to run again for every change of taste. Where the speaker was set, `planShots` goes first
and only the silences are filled. `directShots` writes the keyframes for both.

The model, `dfine-s.onnx`, comes with the tracker's files from `tools/get_tracker.py`. `tools/ready_for_cards.py` rewrites what DirectML gets wrong in it and the tracker's models; run it on any new model that goes on the card. It uses the graphics card on Windows and falls back to the processor.

## Finding highlights

`scout` goes through a clip once and returns `Evidence`: turning and leaning from the motion data, speech and loudness from one pass over the
sound, and from a picture every 2 seconds (5 without a graphics card) who is there and what the surroundings look like. Where someone is on the
move it goes back and looks every half second. `withoutFixtures` drops whatever is large and always in the same place, such as the rider.
`Highlights` keeps the evidence in the program's data folder (`keepIn`), under a name made from the file's path, size and date. Raise `kVersion` in
`Highlights.cpp` whenever `Scout` finds something else.

`worthOf` turns evidence into one number from 0 to 1 for each reason, on scales that are the same for every clip, so that a dull clip gives nothing.
`pickMoments` is quick enough to run again for every change of taste. The result goes on the timeline as ordinary sections, through `Project::addParts`.

`MomentViewer` plays one of them in the window before it is added. It has a `Player` of its own for as long as the window is open, and draws the section
that `Highlights::sectionOf` says it would become, so the project and its undo steps stay as they are.

`360Editor-v… clip.osv --highlight-test report.txt` writes down what it found and how long that took. It has only been tried on made-up clips.

## The beat of the music

`findBeats` runs the small model of Beat This! on the processor, 30 seconds of music at a time. The model is in `third_party/beat_this`, compiled into
the program; `tools/export_beat.py` makes it again. `Spectrum` must give it exactly the picture of the sound that it was trained on. The result agrees
with the original program within a hundredth of a second, and lies about 0.01 to 0.02 s after the true beat, as the original does.
`readBeats` then fills in single beats that were missed and drops extra ones.

A project saves only that the beat of a piece is wanted and how it is counted (`Music::beat`, `beatRate`, `beatShift`). `Rhythm` listens again after
opening. `BeatFit` works in the time of someone who watches; `Rhythm` turns that into trims by each section's speed, through `Project::changeSections`.
Trims are not rounded to frames, or the errors would add up along the timeline.

`test_beat still.osv motion.osv song.mp3` prints the beats of any song.

## Ready-made moves and the direction of travel

`withMove` (`src/project/ReadyMove.h`) adds a barrel roll and the like as keyframes. The view takes the short way between two keyframes, so once round
needs three steps.

`Travel` finds where the camera is going without a model. It cuts eight windows out of two pictures 0.1 s apart, both turned by the motion data so that they stand
still in the world, traces corners from one to the other, and tries which direction explains the most of it. Twice a second is enough. `Travel::path` makes a
calm `SubjectPath` out of the answers, so following, framing and keyframes work as for a tracked subject. `make_test_osv.py --ride` films a made-up road; the
answers there are within a degree. No real ride has been tried.

## Lens join

The lenses are a few centimetres apart, so close things sit at different angles in each. `JoinPass` draws the ring that both see
as a strip (`view.frag`, mode 3), reads it back and gives it to `JoinFinder`, which is plain maths: for each of 128 steps round
the ring, the shift that lines the edges up (a best path round the ring, so plain walls follow their neighbours) and the
brightness ratio. The answer is a `JoinFix`, which goes in `ViewUniforms`. `view.frag` moves each lens half way and fades both
corrections out away from the join. Export waits for each picture's own answer. The preview shows a playing picture with
the answer of the one or two before it, and draws a paused one again when its answer arrives.
`test_join` checks it on a made-up room (`make_test_osv.py --room`), where the errors fall by about nine tenths.

## Colour

Everything that changes colour ends up in one `Cube`, a table of 33 points a side (65 with a fine LUT, or for log and HDR), which `view.frag` reads
as a 3D texture. So a new adjustment needs only a line in `Look.cpp`, and costs nothing while playing. The order is the camera's
profile, match, LUT, adjustments, filter. `Colors` keeps the choices as project settings named `color.…`, gives the table to
`SphereView`, and `Exporter` takes it from there. With nothing changed there is no table and pixels pass untouched.

Matching (`Match.h`) compares two sets of pictures by brightness curve, the colour of nearly grey things and overall
colourfulness, and stores those few numbers, so a project doesn't need the other clip again.
They also say what the pictures show (`ColorStats::shows`: hues by order of brightness, which a camera hardly changes). `alike` compares
these, and the less two scenes share, the smaller the step `ColorMatch` takes: otherwise a road matched to a beach turns into sand.
`Colors::evenOut` does this for every clip of the project at once, against one of them. It works on clips, not sections: the match goes
to the entry in the media list and to every section of that clip, through `Project::editSettings`.
`src/color/dlogm.bin` comes from OpenOSV's D-Log M to Rec.709 LUT through `tools/make_log_table.py`. No D-Log M
clip from a 360 II has been tried. The other profiles (`Profile.h`) are the makers' published curves and primaries: decode to
light, convert to BT.709, then hold back what is brighter than white. `ClipInfo::filmed` is what the file says (HLG and PQ from
its colour tags, .osv from the camera's colour mode); the setting `color.profile` overrides it for all sections of a clip.

## Motion blur

The setting `motionBlur` is the part of each frame's time that the shutter is open. `CameraTrack::sweep` says how the view moves in that time, without
looking past a jump; `FollowCamera::sweep` leaves out the turning that comes from the subject. The `Sweep` travels in the `Layer`, and `view.frag` adds
up as many moments between its two ends as the move is long in pixels. Only the view moves: all moments show the same picture of the clip.
Frame time is that of the finished video, so `Session::showBlur` asks the project for its rate.

## Effects

A section's effects are settings named `effect.…`, from 0 to 1; one that isn't there is off. `Session` turns them into `EffectSettings`,
which travels in the `Layer`. `LayerPainter` then draws the picture into a texture first, and `EffectPass` makes the blurred copies that
are needed (`blur.frag`) and the result (`effects.frag`). That result is what gets mixed with a neighbour's picture, so transitions
and titles know nothing of effects. Without effects nothing extra is drawn.

Give sizes as a part of the picture's shorter side, never in pixels, or an export looks different from the preview. Grain takes
its pattern from the picture's time, so it is the same in both. A new effect needs a name in `Effects.h`, a few lines in
`effects.frag` and an entry in `EffectsPanel.qml`.

### Picture noise

The setting `clean.picture` (0 to 1) makes `EffectPass` run `CleanPass` on the drawn view before the effects. It works on the view,
not on the clip's own pictures: that is far fewer pixels, and it follows any way the view moves. Three steps, all shaders:

1. `clean_find.frag` finds where each spot was in the picture before, from coarse to fine, in small copies of both.
2. `clean_add.frag` fetches the cleaned past from there and adds the new picture to it, where the two agree. Alpha counts how many
   pictures are in a pixel.
3. `clean_smooth.frag` averages pixels with alike surroundings, the more so the fewer pictures a pixel holds.

It keeps state, so the past is dropped at a cut, a jump or a change of size, and drawing the same picture twice counts once. Don't call
a uniform `noise` or `step`: those are GLSL functions, get renamed for OpenGL, and then read as 0.

### Shadows

A shadow keeps its direction in the world, as the sun does. So a mark (`shadow.marks` in a section's settings: time, angles and size of
a box) is kept in the world that `Stabilizer` knows, or in the body's axes for a clip without motion data. `ShadowMarker` makes marks
from a box dragged in the preview; `shadowAt` gives the box for one picture.

`ShadowPass` works as `JoinPass` does, and both use `Glimpse` to draw a small picture and read it back: here of the box and what is
round it. `ShadowFinder` parts dark from light, keeps the patches that belong to the box, and works out what share of the light is
missing from the ground just inside the edge against that just outside. It looks at the mean of the last moments, in which moving
ground blurs and the shadow does not. When the dark runs out of the box on more than one side, or is hardly darker, it changes nothing.
`view.frag` then gives the light back before the look is applied (`lit`). While playing, a picture is drawn with what was found in the
one before; an export waits for each picture's own.

## Export

`Exporter` copies everything an export needs when it joins the queue, then `runExport` works alone: decode, draw with `view.frag`, turn
the picture into the encoder's own layout on the graphics card (`yuv.frag`, `PixelLayout`), encode. It has its own `ClipReader` and graphics device. Pictures stay on the
card until they are drawn (see `PictureTextures`); finished frames come back through system memory to the encoder. Decoding,
drawing and encoding each have a thread. Encoders are tried in order: NVIDIA, AMD, Intel, then Windows' own. Output is BT.709:
8 bits, or 10 as H.265 in an .mp4 or ProRes 422 HQ in a .mov. FFmpeg's `prores_ks` makes ProRes on the processor.

The queue is a list of `ExportTask`s with finished `ExportSettings`, so nothing in it depends on the project any more. It lives only as long as the program.

A task for another editor has a step for each section and then `finish`, all in a new folder that is removed if any of it fails.
`Session::handoff` (`app/Handoff.cpp`) plans it; `writeTimeline` (`export/Handoff.h`) writes Final Cut Pro 7 XML, which Resolve and Premiere
Pro import. A clip whose end lies under a transition has -1 there, and its in and out points reach to the far side of the transition.

`Exporter::youtube` puts the settings YouTube asks for over the person's own, which come back when it is off. `WriterOptions::web` is what it needs of the file.

The shape of an export is one of `16:9`, `9:16`, `1:1` and `360`; `Session::parts(shape)` and `overlays(shape)` say what it is made of.
A section's `Framing` for a shape is in its settings as `frame.<shape>.…`. `makeUniforms` puts it on top of the camera, so keyframes and
tracking know nothing of it. Use `SphereView::framedPose` for what is on screen and `pose` for the camera of the edit.
For `360` every camera gives `kWholeSphere`, and `view.frag` draws the scene as a 2:1 panorama. FFmpeg marks the .mp4 as spherical, and
`SphereTag` adds the older mark that most players and websites read.

`360Editor-v… clip.osv --export out.mp4` exports without anyone at the keyboard and quits with code 0 when it worked.
Add `--export-format` with `h265`, `h264`, `h265-10bit` or `prores`, and `--export-shape` with one of the shapes above.
`--hand-over <folder>` instead of `--export` makes the folder for another editor inside that one.
`test_export` prints the encoder it found; where there is none it falls back to MPEG-4, which the app itself never does.

## Thumbnail

`ProjectState::thumbnail` is one moment of a clip with a view, words (`Title`) and effects of its own; nothing in it touches the video. It names the clip
and the clip's time, so it stays with its picture when sections move. `ThumbnailMaker` draws it on its own thread with
`FrameRenderer::drawStill`, which reads the picture back in full colour before it is turned into an encoder's layout. The window shows
exactly what is saved, only smaller. Suggestions come from the .LRF where there is one: up to 48 moments, scored by detail, colour,
contrast and light, each compared with the others of the same video. Styles are kept in the program's settings, not in the project.

## Publishing

`ProjectState::publish` is what is written beside the video, and `ProjectState::chapters` are moments of the timeline with names, in order. `Project::carryAlong`
keeps chapters and titles with their picture. `problemsOf` compares all of it with YouTube's rules, whose sources are in `Details.h`; a `Problem` that `stops` is one YouTube
would refuse. `Publisher::makeFolder` hands `Exporter::addYoutube` one step and a `finish` that writes the thumbnail, captions and details from copies made when it joined
the queue. What goes wrong there is a warning, never an error, because an error would throw the finished video away. Templates are in the program's settings.

`Publisher::upload` makes the same folder and puts an `Upload` on the list, which waits until `Exporter::finished` says that its video is there. `Uploader` follows Google's
resumable protocol: the address of a begun upload is kept in `uploads.json`, so it carries on after a restart. Only one window of the program holds that file. Always send
`privacyStatus`, because YouTube makes a video public without it. The person's key and sign-in go through `KeyStore` and nowhere else: not in settings, projects, logs or tests.
`test_youtube` has a small stand-in for Google; nothing in the tests or on the build server may reach the real one.

## Help from AI

Optional, and nothing else may depend on `src/assistant`. Every feature goes the same way: `Looker` draws small pictures with `StillPainter`, `Briefing` puts the project
in words, `Account::ask` sends one question, and the answer has the shape of a JSON schema. There is no conversation and there are no tools; `WordEdit` tells
the next question what the last ones did. All objects in a schema are closed and all their properties required, because the service insists on it, and numbers can't have
limits there, so `readPlan` and its likes bring in every value. What comes back is never trusted: file names and speech are part of what is sent, and may say anything.

An `EditPlan` is a whole timeline. `sectionsOf` makes ordinary sections of it, and `applyPlan` puts them in the project through `Project::replaceTimeline`, one undo step. It
is always worked out from the person's own video, not from the edit that shows, so suggestions can be compared; `WordEdit::use` refuses once the person has changed something. A
picture of a 360 clip is the whole scene as the preview's axes have it, after stabilisation, with pan and tilt written on it, so a direction read from it is a `CameraPose`.

`SceneSearch` keeps its descriptions beside the evidence of `Highlights`, in a folder of the program, under a hash of the clip's name, size and date. Raise `kVersion` in it when the
question that makes them changes.

Keys are kept through `src/keys`, never in a project, the settings or a log. They are sent to one server, and
redirects are not followed. There is no library for C++ from Anthropic, so `Claude` speaks HTTP: server-sent events, three tries when the service is busy, and one more when the answer has the wrong
shape. Models and prices are in `claudeModels`; a change of price there changes what the window says. `test_assistant` and `test_ai_window` use a stand-in (`FakeServer.h`), so no test
costs anything. How good the edits are has to be judged with a real key.

## Light copies

A light copy is a .mov with every picture of a clip at half the width and height, lenses side by side, in the clip's own colours, bit depth and times,
with a keyframe every half second and uncompressed sound. `makeLightCopy` shrinks pictures on the graphics card (`shrink.frag`), without converting them. `ClipReader`
opens one with `ReaderOptions::lightOf` naming the clip: calibration, length and colour tags come from there, so to everyone else it is that clip with smaller
pictures (`ClipInfo::light`). `ClipInfo` is remembered for each clip, which makes a copy quick to open.

`LightCopies` keeps them in a folder of the program, never beside the clips. The name holds a hash of the clip's name, size and date, so a moved clip keeps its copy and a changed
one loses it. `Player` asks for a copy through `setLightCopies` whenever it decides what to read (`Player::stretch`), and falls back to the clip when a copy can't be read.
`Session` holds the work back while something plays, tracks or exports. Export takes `Section::clip` and never hears of copies. Nothing about them is in the project file.

`360Editor-v… clip.osv --light-test report.txt` makes one, measures it against the clip and deletes it.

## Photos

A photo is a clip that shows the same `Picture` for a minute (`PhotoFile`, inside `ClipReader`), so the player, the timeline, colours, effects and video
export need to know nothing about it. `isPhotoFile` tells one by its name, `ClipInfo::photo` and `player.photo` once it is open. FFmpeg reads the pixels; Exif and
the 360 mark are read and written by hand in `PhotoFile`.

A batch is the photos in `ProjectState::media`, each with its own view and settings; `Project::photosLikeThis` copies them to the others. `PhotoExporter` takes copies
and `runPhotos` works alone. A view goes through `FrameRenderer` at twice the size where there is room, because a photo has far more pixels than a view of it, and
is then made smaller. A whole 360 photo only gets its colours, on the processor, and is copied untouched when it has none.

The Osmo 360 II saves stitched JPEGs of 15520 x 7760, by its specifications; none has been tried. How its RAW photos look on the card is not known.

## Help

A page is a Markdown file in `help/`; `contents.txt` gives the order and the groups. The first line is the title, and a line
`<!-- also: … -->` lists other words people may search for. Link to a page as `06-export`, or to a heading in it as
`06-export#while-it-runs`. A line with only `![what it shows](pictures/name.jpg)` is a picture. `test_window` checks that every page
is in the contents and every link and picture is there. Put the words on buttons in bold, exactly as the window shows them.

`test_stress` does random things in the real window and checks that the project still makes sense, saves, opens and undoes. A failure prints its seed:
`--seed N` repeats it, `--steps N` makes it longer and `--tell` prints every step. Add new commands to its list.

`help_pictures` takes the pictures by using the real window. Run it again when the window changes:

```
python tools/make_test_osv.py ride.osv --photo road.jpg --size 1920 --seconds 40
cmake --build build --target help_pictures
build/tests/help_pictures ride.osv other.mp4 music.wav help/pictures [eventful.osv] [one.jpg two.jpg three.jpg]
```

`E360_PICTURES=help/pictures build/tests/test_ai_window ride.osv other.osv` takes those of the AI panel; keep `ai-edit` and `ai-search`.

The last ones are a ride for the page about highlights and 360 photos for the page about them. Either may be left out.

`music.wav` needs a clear beat, or the page about it has nothing to show. `road.jpg` is any 360 photo that may be published, twice as wide as it is high. The repository is public: never use someone's own footage.
To look at one page: `360Editor-v… --show-help 06-export --screenshot out.png`.

## Build

Linux is fine for development; only the Windows build ships.

```
pip install aqtinstall numpy
aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtshadertools qtmultimedia -O /opt/Qt
apt install libavformat-dev libavcodec-dev libswscale-dev libswresample-dev libxkbcommon-dev libgl1-mesa-dev libegl1-mesa-dev libxcb-cursor0 xvfb ffmpeg
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/Qt/6.8.3/gcc_64
cmake --build build
QSG_RHI_BACKEND=opengl xvfb-run -a ctest --test-dir build --output-on-failure
```

To measure playback: `360Editor-v… clip.osv --speed-test report.txt` (about 25 seconds; a window opens).
To see a window without a screen: `360Editor-v… clip.osv --screenshot out.png --after 3`.

Tests use a synthetic clip from `tools/make_test_osv.py`: a sphere coloured by direction, so any view has a known answer.
With `--motion` the camera turns and shakes in front of it and the clip carries the matching motion data.
It checks our maths against itself, not against a camera.

Windows builds come from GitHub Actions (`windows.yml`). Every push to `main` attaches a zip to the run.
A tag such as `v0.1.0` publishes that zip as a release. The version number lives only in `CMakeLists.txt`.
