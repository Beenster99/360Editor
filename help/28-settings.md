# App settings
<!-- also: preferences options configure default memory ram gpu graphics card performance slow storage folder location api key about version setup -->

These settings hold for the whole program, whichever project is open. Choose the button with the two sliders at the top of the window, or **App settings** in the **File** menu. A change counts at once.

What belongs to one project, such as its shape and size, is in its own [project settings](08-projects#start-a-project).

## General

| Setting | What it does |
| --- | --- |
| **Open the project I worked on last** | 360Editor starts where you left off, instead of with an empty window |
| **Show the first steps beside the picture** | The small card that explains the first things to do |
| **Exports start with** | The format and quality that the [export window](06-export) begins with. You can choose others for one export |
| **Back to the original settings** | Puts back these settings, the ones under **Default project settings** and **Memory and GPU**, and the usual folders |

## Default project settings

What every new project starts with: the picture shape, the frame size and the frame rate, and whether shake is removed and the horizon kept level in 360 clips you add. This also counts when you open a clip without making a project first. Projects you have already keep their own settings.

## Memory and GPU

The top of the page shows how much memory 360Editor uses now.

- **Memory for pictures that wait to be played.** More makes 8K play more evenly. Less leaves room for other programs. The slider goes from 250 MB to 4000 MB, and 750 MB is usual. At least three pictures always wait, which can be a little more than 250 MB in 8K.
- **Other clips kept open.** Going back to a clip that is still open is quicker, but an open 8K clip takes a good deal of memory.

These two are limits for playing. Tracking, AI and exporting take what they need on top.

What the graphics card, or GPU, does:

| Choice | When |
| --- | --- |
| **Everything it can** | Usually the best |
| **Video only** | When the card has too little memory for tracking beside 8K video. The processor then finds and follows subjects and makes extra frames, which takes much longer |
| **As little as possible** | When the card or its driver gives trouble. The processor decodes your clips too, so 8K needs [light copies](03-playback#light-copies) to play smoothly |

The picture is always drawn by the card.

## Media storage

Choose where new things go:

| Folder | What it is for |
| --- | --- |
| **Projects** | Where a new project is saved |
| **Footage** | Where **Open** and **Import** look first |
| **Finished videos** | Exports, and folders for YouTube or another editor |
| **Finished photos** | Photos you export |
| **Voice-overs** | The sound files of [voices made with AI](27-ai#a-voice-over) |
| **Light copies** | The smaller copies for smooth playing. You can delete them all here |

Files that are there already are not moved. The curved arrow goes back to the usual folder. If a folder is on a drive that is not connected, the usual one is used until it is back.

## AI and accounts

Here you connect the services that work with an account of your own: [Claude and ElevenLabs](27-ai#connect-your-account), and [YouTube](27-upload). You also choose the Claude model and see what it has cost. All of it is optional.

## About

The version you have, what is new in it, and a way to [report a problem](04-problems#reporting-a-problem).
