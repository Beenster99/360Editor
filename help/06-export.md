# Exporting a video
<!-- also: render save video output mp4 codec bitrate share youtube hevc 4k prores queue batch several vertical tall wide shorts reels vr headset spherical equirectangular panorama davinci resolve premiere pro xml timeline handoff hand over edit elsewhere -->

Exporting turns the view you have chosen into an ordinary video that any editor can open. Your original clip is not changed.

1. Set the view, keyframes, trim and picture shape you want.
2. Choose **Export**, at the top right.
3. Check the settings, then choose **Export**. Size and frame rate start as they are in your [project settings](08-projects).

To save photos, see [Photos, one or many](25-photos#saving-them).

The video goes to your Videos folder unless you choose **Change**. It is made while you [go on editing](06-export#the-queue).

![The export window](pictures/export.jpg)

| Setting | What to choose |
| --- | --- |
| Shapes | One video for each tick, all from the same edit. [More](06-export#several-shapes-from-one-edit) |
| Size | **4K** to cut together with other 4K footage. The numbers follow the picture shape. |
| Format | **H.265** gives smaller files. Choose **H.264** if another program can't open them. The other two are explained below. |
| Quality | **Best** if you will edit the video again. **Smaller file** for sharing. |
| Frame rate | The rate of the footage you will mix it with. A lower rate skips frames and a higher one repeats them (unless you have [extra frames](15-speed#make-slow-motion-smooth) made), so **Same as the footage** is smoothest. With clips of different rates, that is the one most of the video has. |
| Sound | Clear the tick for a silent video, for example if you will add sound in another editor. It leaves out music too. |

Exports always use the full-quality clip, even while you are playing a [light copy](03-playback#light-copies) or the small preview file.

## For YouTube

Choose **For YouTube** at the top of the export window. It picks what YouTube asks for: a wide video in H.264, with enough quality that YouTube has something good to work from, and sound at a high quality. You only choose the size and the frame rate. The app remembers it for your next video.

![The export window, set for YouTube](pictures/youtube.jpg)

- Keep **4K**, even if few people watch in 4K. YouTube gives larger videos better quality, and that shows on a phone too.
- Leave the frame rate at **Same as the footage** unless you mix clips with different rates.
- At the end the file is written once more, so the last moment takes a little longer.
- **Publish** does the same and adds the thumbnail, captions, title and description. [More](26-publish)

For a video that people can look around in, use **Finished video** and tick [360 video](06-export#360-video).

## 10-bit H.265 and ProRes

Your camera records finer steps of colour than ordinary video keeps. Two formats keep them, which helps when you will change the colours again in another editor, and stops bands showing in clear skies.

- **H.265 10-bit** is about as large as ordinary H.265 and needs a fairly recent graphics card.
- **ProRes 422 HQ** makes a .mov file that is quick to edit, but very large: 4K at 30 frames a second takes up to 7 GB a minute. The processor makes it, so it takes longer to export.

If you only want to watch or share the video, ordinary **H.265** looks the same.

## Several shapes from one edit

Tick more than one shape to get a wide video and a tall one, for example, from the same edit. Each becomes a file with the shape in its name.

A tall picture shows less at the sides. To check what is left, choose the other shape under the picture and play the video. If something important is cut off, open the **View** tab and use **Framing for 9:16 only**: it moves the picture for that shape and leaves the others as they are. For ordinary video this is in the **Clip** tab, where **Fill the picture, without bars** makes it fill the shape. **Same framing for all sections** copies the framing to the whole timeline. Choose your main shape again when you are done.

## 360 video

Tick **360 video** to make a video in which the viewer looks around, in a headset or on websites such as YouTube. It shows everything the camera saw.

- It faces the way your view points at the start of each section. Later camera moves are left out, because a scene that turns by itself makes people ill.
- Steadying, colours, transitions, music, titles and [GPS gauges](25-gps) are kept. Titles, gauges and ordinary video hang in front of the viewer like a screen. The effects that work from the edges or blur the picture are left out.
- Choose **8K** or **5.7K** with **H.265**. A viewer sees only a small part at a time, so a small size looks soft. **H.264** goes no further than 4K.
- The file says that it is a 360 video, so players and websites should recognise it. YouTube needs some time after the upload before you can look around.

## For another editor

To finish a film in DaVinci Resolve or Premiere Pro, choose **For another editor** at the top of the export window, or **Export for another editor** in the **File** menu. It makes a folder with:

- a video of each section, numbered in the order of the timeline, with your view, colours, effects, speed and volume in it
- the GPS gauges, as part of those videos
- your titles as see-through pictures, and your music as sound files
- **captions.srt**, if you turned on [captions](25-transcript#captions). Import it in the other editor as subtitles
- a timeline, a file that ends in **timeline.xml**, that puts them all in their places

**In DaVinci Resolve**, choose **File**, **Import**, **Timeline**, and then the timeline file. **In Premiere Pro**, choose **File**, **Import**. Keep the folder where it is afterwards, because the other editor reads the videos from it.

- Each video has up to a second more at both ends than your edit uses, so that you can still move a cut. There is no more where the clip itself ends, beside a fade through black or white, or in a section that changes speed on the way.
- A dissolve stays a dissolve that you can change. Wipes, slides, pushes and zooms become a dissolve. Where a clip has too little left beyond the cut the dissolve gets shorter, and the queue tells you.
- Titles can be moved and trimmed, but their words can't be changed there. Do that here first.
- For the format, **ProRes 422 HQ** keeps the most and is quick to edit. If the other editor can't open the videos, try **H.264**.

## The queue

Every export joins a queue, and they are made one after the other. **Export** starts straight away. **Add to queue** only lines a video up, so that you can add more, even from other projects, and start them together, for example overnight. The computer stays awake until the queue is done.

Close the window and go on editing if you like. Each video is made the way your edit was when you added it, and later changes don't affect it. The number beside **Open** shows how far it is: click it to see the queue again, or choose **Export queue** in the **File** menu.

| Button | What it does |
| --- | --- |
| **Start** | Makes everything that waits |
| **Stop** | Stops the one being made, and holds the others |
| The cross | Takes a video out. If it is being made, the queue goes on with the next |
| **Try again** | Makes one that failed or was stopped |
| **Clear finished** | Tidies the list. Your files stay where they are |

If one fails, the queue goes on with the next. Closing the program empties the queue, and it asks first.

## While it runs

The queue shows how much is left and what is doing the encoding. If it says **Windows, without the graphics card**, the export is much slower: update your graphics driver. Playing 8K footage at the same time slows an export down.

**Stop** deletes the unfinished file. A file that ends in .part is an export that was cut short, for example by a power cut. You can delete it.

## When an export fails

| Message | What to do |
| --- | --- |
| The disk is full | Make room, or choose **Change** and another disk. |
| This PC's graphics card can't make 10-bit H.265 | Choose **H.265** or **ProRes 422 HQ**. |
| This PC can't make video at this size | Choose **H.264**, a smaller size, or update the graphics driver. |
| The graphics card ran out of room, or stopped responding | Close other programs that use it, such as games or another editor, and try again. |
| That is an original clip | Choose another name, so that your footage is not overwritten. |
| The clip could only be read up to a certain time | The file is probably damaged or was copied only part of the way. Copy it from the camera again. |
| The graphics card could not be used for the extra frames | The video is fine, but took longer. Update the graphics driver before the next one. |
| The extra frames could not be made | [Slow motion](15-speed#make-slow-motion-smooth) shows some pictures twice instead. If a file is missing, extract the whole zip again. |
| Missing from the export | The project uses a music file that can't be found or read. Put it back in its place, or remove it. |
