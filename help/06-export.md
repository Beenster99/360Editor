# Exporting a video
<!-- also: render save video output mp4 codec bitrate share youtube hevc 4k prores -->

Exporting turns the view you have chosen into an ordinary video that any editor can open. Your original clip is not changed.

1. Set the view, keyframes, trim and picture shape you want.
2. Choose **Export**, at the top right.
3. Check the settings, then choose **Export**. Size and frame rate start as they are in your [project settings](08-projects).

To save photos, see [Photos, one or many](25-photos#saving-them).

The video goes to your Videos folder unless you choose **Change**.

![The export window](pictures/export.jpg)

| Setting | What to choose |
| --- | --- |
| Size | **4K** to cut together with other 4K footage. The numbers follow the picture shape. |
| Format | **H.265** gives smaller files. Choose **H.264** if another program can't open them. The other two are explained below. |
| Quality | **Best** if you will edit the video again. **Smaller file** for sharing. |
| Frame rate | The rate of the footage you will mix it with. A lower rate skips frames and a higher one repeats them (unless you have [extra frames](15-speed#make-slow-motion-smooth) made), so **Same as the footage** is smoothest. With clips of different rates, that is the one most of the video has. |
| Sound | Clear the tick for a silent video, for example if you will add sound in another editor. It leaves out music too. |

Exports always use the full-quality clip, even while you are playing the small preview file.

## 10-bit H.265 and ProRes

Your camera records finer steps of colour than ordinary video keeps. Two formats keep them, which helps when you will change the colours again in another editor, and stops bands showing in clear skies.

- **H.265 10-bit** is about as large as ordinary H.265 and needs a fairly recent graphics card.
- **ProRes 422 HQ** makes a .mov file that is quick to edit, but very large: 4K at 30 frames a second takes up to 7 GB a minute. The processor makes it, so it takes longer to export.

If you only want to watch or share the video, ordinary **H.265** looks the same.

## While it runs

The window shows how much is left and what is doing the encoding. If it says **Windows, without the graphics card**, the export is much slower: update your graphics driver.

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
