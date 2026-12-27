# Uploading to YouTube
<!-- also: youtube upload account channel sign in login google key api client secret json oauth private unlisted public schedule scheduled publish later subtitles quota resume broken connection -->

360Editor can send a finished video to your channel, together with its title, description, tags, chapters, thumbnail, captions and playlist. You need a free key of your own from Google, which you make once.

![The upload window](pictures/upload.jpg)

1. Fill in the details under [Publish](26-publish) and choose **Upload…**.
2. Choose who can watch it.
3. Choose **Make the video and upload it**.

The video is made first, in a folder as [described here](26-publish#the-folder), and stays there. Then it goes up by itself. You can go on editing. The button beside **Open** at the top of the window shows how far it is, and so does **Uploads to YouTube** in the **File** menu.

## Who can watch it

| Choice | What it means |
| --- | --- |
| **Only me (private)** | Nobody else sees it. Look at it on YouTube, then make it public there |
| **People with the link (unlisted)** | It doesn't show in searches or on your channel |
| **Everyone (public)** | As soon as it is uploaded |
| **Everyone, from a day I choose** | Private until then. YouTube makes it public at that time, also when your computer is off |

Tick **This video is made for children** only if it is. YouTube turns off comments and other things for those videos.

## If the connection breaks

The upload waits and carries on where it was. If you close the program or turn the computer off, it carries on the next time you start 360Editor. **Stop** and **Carry on** work the same way. YouTube keeps a half-finished upload for about a week. After that it starts from the beginning.

Leave the video in its folder until it is uploaded.

## Make your key

Google asks every program that uploads to YouTube for a key. With your own, nobody else is involved, and it works for your Google account only. It costs nothing. Google changes its pages now and then, so a button may have a slightly different name.

1. Open [Google's page for personal use](https://console.cloud.google.com/auth/overview/personal) and sign in with the Google account of your channel.
2. Give the project a name, such as "My uploads". If you are asked for the type of application, choose **Desktop app**.
3. Download the key as a **JSON** file when Google offers it. Google shows the whole key only this once. If no file is offered, open [Clients](https://console.cloud.google.com/auth/clients), choose **Create client**, then **Desktop app**, and download it there.
4. Open the [YouTube Data API](https://console.cloud.google.com/apis/library/youtube.googleapis.com), check that your new project is chosen at the top, and choose **Enable**.
5. In 360Editor, choose **Publish**, then **Upload…**, then **Choose the key file…**.
6. Choose **Sign in**. Your browser opens Google's page. Allow 360Editor to use your YouTube account, then come back.

Then delete the downloaded file, or keep it somewhere safe. Treat it like a password: don't send it to anyone.

## Your account and your privacy

- You sign in on Google's own page. 360Editor never sees your password.
- Your key and your sign-in are kept by Windows, in its Credential Manager, for your Windows account only. They are never in a project.
- Your videos and details go straight from your computer to YouTube.
- **Sign out** removes the sign-in here and at Google. **Use another key** forgets the key too. You can also take away the access in your [Google account](https://myaccount.google.com/connections).

## When something goes wrong

**Google says that access is blocked, or shows an error with "mismatch".** Sign in with the Google account that you made the key with.

**"The YouTube Data API is not switched on for your key."** Do step 4 above, wait a few minutes, then choose **Carry on**.

**"Google has ended your sign-in."** Sign in again. Uploads that were waiting go on by themselves. If it happens every week, your key was made for testing: make a new one from the page for personal use.

**The thumbnail was not added.** YouTube takes your own thumbnail only when your account is verified. The picture is in the folder, so you can add it in YouTube Studio.

**The video was not added to the playlist.** The playlist has to be on your channel already, with the same name. 360Editor doesn't make new ones.

**You can't get a key, or don't want one.** Choose **Make the folder** and upload it on YouTube yourself. [More](26-publish#the-folder)
