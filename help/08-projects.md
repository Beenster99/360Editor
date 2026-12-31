# Projects, trimming and undo
<!-- also: save load crop trim undo redo recover crash autosave backup settings -->

A project is a file that holds your whole edit. Save it, close 360Editor, and carry on another day.

## Start a project

Choose **New project** in the **File** menu, or in the empty window. Choose what the finished video should be, then **Create project** and import your clips.

| Setting | What it does |
| --- | --- |
| Picture shape | **16:9** for screens, **9:16** for phones, **1:1** for a square |
| Frame size | How large the finished video is. **4K** fits together with other 4K footage |
| Frame rate | The rate of the footage you will mix it with, or **Same as the footage** |

New projects begin with the choices in the [app settings](28-settings#default-project-settings).

To change them later, choose the project's name at the top of the window, or **Project settings** in the **File** menu. Every export starts from them, and you can still choose another size or rate for one export. The preview plays at the footage's own rate.

You can also just open a clip and start. It becomes a project when you save it.

## Save and come back

Choose **Save** to save a project. It is a small file ending in .360project that holds your timeline and all your settings. It points to your clips and does not contain them, so keep the clips. **Save project as**, in the **File** menu, saves it under another name.

Open a project with **Open**, or drop it on the window. **Open recent**, in the **File** menu, lists the last ones, and so does the empty window. A project opens at the place where you last saved it. If you move the clips and the project together they still find each other. Otherwise 360Editor asks where a clip is now.

Projects from older versions open as before. A project with several clips can't be opened in version 0.2 or older.

If somebody else saved the project since you opened it, perhaps you yourself in a second window, **Save** asks before it replaces that version. **Save as another** keeps both.

## When a clip is gone

A project needs its clips. If one is no longer where it was, for example on a drive that is not connected, 360Editor asks when you open the project:

- **Find the clip** lets you show where it is now. Other missing clips in the same folder are then found too.
- **Open without it** opens the project all the same. The clip keeps its place on the timeline, with everything you did to it, and says **Can't be opened**. You can edit the rest.

To find it later, choose the folder on its card in the **media base**, or **Find this clip** where the picture should be. If you connected the drive again, choose the same file. Playing stops where the clip should be, and you can export once every clip on the timeline is there.

## If 360Editor closes unexpectedly

While you edit, 360Editor keeps a separate copy of work you have not saved yet. After a crash or a power cut it offers that copy the next time you start. Choose **Open unsaved work** to carry on, then **Save**. **Not now** keeps the copy for the next time, and **Delete it** throws it away. At most the last few seconds are lost. You can also [save a report](04-problems#reporting-a-problem) of what went wrong.

Your own project file only changes when you choose **Save**. If you close 360Editor yourself and choose not to save, the copy is deleted.

## Trim

Drag the yellow handles at the ends of the clip or section on the timeline. Or go to a frame and choose **Start here** or **End here**. Playback stays inside the part you keep. **Clear trim** brings the whole clip back.

## Undo

Choose the curved arrows above the timeline to undo or redo. You can undo everything since you opened the clip or project. Your original footage is never changed.

Next: [exporting](06-export)
