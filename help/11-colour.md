# Colour
<!-- also: color grade grading filter lut log hdr white balance saturation brightness d-log match -->

Open the **Colour** tab to change how a clip looks. You see each change at once, and the export matches the preview. Your project remembers the settings, **Undo** takes them back, and **Reset colour** removes them all.

## Filter

Choose a ready-made look, then set how strong it is. **None** takes it off. The filters are in the [Effects panel](16-effects) on the left too, each with a picture.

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

It compares brightness, contrast, white balance and how strong colours are. The more alike the two scenes are, the further it goes. When they show different things, such as a beach and a street, it only makes a small change, because most of the difference is then in the scene and not in the camera. The other clip is only read, never changed. HDR is recognised. If this clip was filmed in a log profile, choose that under **Filmed in** first. The clip you match to must say so itself: log footage from most cameras doesn't, so convert that before you match to it, or add it to the project and use **Even out all clips**.

## Even out all clips

When a project has clips from several cameras, match them all in one go.

1. Choose **Even out all clips…** in the **Colour** tab, or **Even out colour across clips…** in the **Tools** menu.
2. Click the clip whose colours you like best. The others will follow it.
3. Choose **Match all clips**. The small pictures show what each clip looks like now.

Each clip has a **Strength** of its own, and the cross beside it brings back its own colours. A clip's match counts everywhere you use it, also in parts you add later. You can still change the colours of each section in the **Colour** tab.

If the clip you chose has a filter, a LUT or adjustments, the others get those as well. They replace what those clips had. Clear the tick to match only the camera's colours.

Clips of the same place meet closely. A clip that shows something quite different only moves a little towards the one you chose.

360Editor looks at a few moments of each clip, in the view you use. If one comes out wrong, lower its strength, or go to a section of it that shows a typical scene and use **Match another clip** there.

## LUT

A LUT is a look saved in a .cube file. Many are sold or given away for other editors, and most of those work here. The project remembers where the file is, so keep it in the same place.

LUTs that convert a camera's log footage expect that kind of footage. On ordinary clips they give harsh colours.

## HDR and log footage

**Filmed in** says how the camera recorded its colours, and turns them into normal ones, so that all clips start out alike. It counts for the whole clip, wherever you use it.

HDR clips (HLG and HDR10) are recognised, and so are .osv clips filmed in D-Log M. Most other log footage doesn't say what it is. If a clip looks grey and flat, choose the profile you filmed in:

| Camera | Profiles |
| --- | --- |
| DJI | D-Log M, D-Log |
| iPhone | Apple Log |
| Canon | Canon Log 3 with Cinema Gamut |
| Fujifilm | F-Log2 |
| Nikon | N-Log |
| Panasonic | V-Log |
| Sony | S-Log3 with S-Gamut3.Cine |

Choose this before you match clips: changing it removes the clip's match. Don't add a LUT that converts the same log footage as well, because that would convert the clip twice. For a profile that isn't in the list, such as GoPro's, leave **Normal colour** and use the maker's LUT.

Exports are always in normal colour, not HDR. Very bright parts of an HDR clip are toned down to fit.
