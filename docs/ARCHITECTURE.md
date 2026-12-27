# How 360Editor is put together

C++20, Qt 6.8 Quick, FFmpeg. Everything heavy happens in three small libraries; the QML on top only shows state.

| Folder | What it holds | May use |
| --- | --- | --- |
| `src/media` | Files: probing, decoding (`ClipReader`), lens calibration (`SphereModel`). No Qt. | FFmpeg, OpenOSV |
| `src/render` | The one renderer: `view.frag`, the numbers it needs (`ViewUniforms`), the preview item (`SphereView`) | `media`, Qt Quick |
| `src/app` | `Player` (decode thread, clock, sound), `Help`, QML | everything |
| `third_party/openosv` | Vendored parser and lens maths. Its README lists local changes. | |
| `help`, `packaging` | Help pages (compiled in), release notes, licences, `package.ps1` | |

## Rules that keep the pieces compatible

- **Axes.** Body: +X right, +Y forward, +Z up. Lens: +x image right, +y image down, +z out of the glass.
- **Pictures** are always NV12 or P010, with one `Picture` per lens. `SphereModel::lens[i]` describes `FrameSet::picture[i]`.
- **Time** is seconds from the start of the clip, as `double`. A frame is found by its time, never by counting.
- **One renderer.** Export must draw with `view.frag` and `makeUniforms`, so it matches the preview.
- **Original files are read only.** Never write beside them without asking.
- **LGPL only.** Never ship a GPL FFmpeg (no x264 or x265). Encode with the graphics card or Media Foundation.
- **Words on screen** are plain and short. New features add to a page in `help/` and a line in `packaging/RELEASE_NOTES.md`.

## Osmo 360 II

The owner's camera is an Osmo 360 II. Checked on two real 8K clips (24 and 60 fps): schema name `dvtm_OQ102.proto`, Avata 360
field layout, front lens in the first video track. The calibration measures both lenses from the front lens, not from the body;
`readDjiSphereModel` turns that into our body axes. The motion sensor's axes are OpenOSV's Avata 360 ones: worldFromBody times
`productMount()` gives the attitude of our body axes. Do not apply the mount a second time to the lenses.

## Build

Linux is fine for development; only the Windows build ships.

```
pip install aqtinstall numpy
aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtshadertools qtmultimedia -O /opt/Qt
apt install libavformat-dev libavcodec-dev libswscale-dev libswresample-dev libgl1-mesa-dev libegl1-mesa-dev libxcb-cursor0 xvfb ffmpeg
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/Qt/6.8.3/gcc_64
cmake --build build
QSG_RHI_BACKEND=opengl xvfb-run -a ctest --test-dir build --output-on-failure
```

To see a window without a screen: `360Editor-v… clip.osv --screenshot out.png --after 3`.

Tests use a synthetic clip from `tools/make_test_osv.py`: a sphere coloured by direction, so any view has a known answer.
It checks our maths against itself, not against a camera.

Windows builds come from GitHub Actions (`windows.yml`). Every push to `main` attaches a zip to the run.
A tag such as `v0.1.0` publishes that zip as a release. The version number lives only in `CMakeLists.txt`.
