# Colour

Open the **Colour** tab to change how a clip looks. You see each change at once, and the export matches the preview. Your project remembers the settings, **Undo** takes them back, and **Reset colour** removes them all.

## Filter

Choose a ready-made look, then set how strong it is. **None** takes it off.

## Adjust

| Setting | What it does |
| --- | --- |
| **Exposure** | Makes everything brighter or darker, in stops. Bright skies keep some of their shape. |
| **Contrast** | Moves dark and bright parts further apart, or closer together. |
| **Highlights** | Changes only the bright parts. Move it left to calm a bright sky. |
| **Shadows** | Changes only the dark parts. Move it right to see into the shade. |
| **Temperature** | Right is warmer, left is cooler. |
| **Tint** | Right is pinker, left is greener. |
| **Saturation** | How strong colours are. All the way left is black and white. |

## Match another clip

This makes 360 footage cut together with footage from another camera.

1. Turn the view to a typical part of the clip, in the light you will use.
2. Choose **Choose a clip to match** and pick a clip, or a picture, from the other camera. One filmed in the same place and light works best.
3. Use **Strength** if the change is too much, then fine-tune with the sliders.

It compares brightness, contrast, white balance and how strong colours are. The two need not show the same thing. The other clip is only read, never changed. If it was filmed in a log profile or HDR, convert it first.

## Even out all clips

When a project has clips from several cameras, match them all in one go.

1. Choose **Even out all clips…** in the **Colour** tab, or **Even out colour across clips…** in the **Edit** menu.
2. Click the clip whose colours you like best. The others will follow it.
3. Choose **Match all clips**. The small pictures show what each clip looks like now.

Each clip has a **Strength** of its own, and the cross beside it brings back its own colours. A clip's match counts everywhere you use it, also in parts you add later. You can still change the colours of each section in the **Colour** tab.

If the clip you chose has a filter, a LUT or adjustments, the others get those as well. They replace what those clips had. Clear the tick to match only the camera's colours.

360Editor looks at a few moments of each clip, in the view you use. If one comes out wrong, lower its strength, or go to a section of it that shows a typical scene and use **Match another clip** there.

## LUT

A LUT is a look saved in a .cube file. Many are sold or given away for other editors, and most of those work here. The project remembers where the file is, so keep it in the same place.

LUTs that convert a camera's log footage expect that kind of footage. On ordinary clips they give harsh colours.

## D-Log M

**Filmed in D-Log M** turns DJI's flat log colours into normal ones. For .osv clips it is set for you. Turn it on yourself for a D-Log M clip from another DJI camera. Don't add a D-Log M LUT as well: that would convert the clip twice.
