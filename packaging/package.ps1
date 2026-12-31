# Gathers everything the app needs into dist\360Editor-vX.Y.Z and zips it.
param([Parameter(Mandatory)][string]$Build, [Parameter(Mandatory)][string]$Ffmpeg)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$exe = Get-ChildItem $Build -Recurse -Filter "360Editor-v*.exe" | Select-Object -First 1
if (-not $exe) { throw 'Build the app first.' }
$out = "$root\dist\$($exe.BaseName)"
Remove-Item "$root\dist" -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $out | Out-Null
Copy-Item $exe.FullName $out

windeployqt --release --no-translations --no-opengl-sw --compiler-runtime --qmldir "$root\src\app\qml" "$out\$($exe.Name)"
if ($LASTEXITCODE) { throw 'windeployqt failed' }
# We bring our own FFmpeg; Qt's copy uses the same file names and is not needed for sound.
Remove-Item "$out\multimedia\ffmpegmediaplugin.dll" -ErrorAction SilentlyContinue
foreach ($lib in 'avcodec', 'avformat', 'avutil', 'swresample', 'swscale') {
    Remove-Item "$out\$lib-*.dll" -ErrorAction SilentlyContinue
    Copy-Item "$Ffmpeg\bin\$lib-*.dll" $out
}
# The Visual C++ runtime sits beside the app so nothing has to be installed.
Remove-Item "$out\vc_redist*.exe" -ErrorAction SilentlyContinue
$crt = Get-ChildItem "$env:VCToolsRedistDir\x64" -Directory -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
Copy-Item "$($crt.FullName)\*.dll" $out

# The tracker: ONNX Runtime and DirectML from the build, and the model.
foreach ($dll in 'onnxruntime.dll', 'DirectML.dll') { Copy-Item "$($exe.DirectoryName)\$dll" $out }
if (-not (Test-Path "$root\tracker\sam2-see.onnx")) { throw 'Make the tracker files first: tools/get_tracker.py' }
New-Item -ItemType Directory "$out\tracker" | Out-Null
Copy-Item "$root\tracker\sam2-*.onnx", "$root\tracker\dfine-s.onnx", "$root\tracker\between.onnx", "$root\tracker\voice.onnx", "$root\tracker\speakers.onnx" "$out\tracker"

Copy-Item "$root\packaging\RELEASE_NOTES.md" "$out\Release notes.md"
$lic = New-Item -ItemType Directory "$out\licenses"
Copy-Item "$root\packaging\THIRD_PARTY.md" $lic
Copy-Item "$root\third_party\openosv\LICENSE" "$lic\OpenOSV-LICENSE.txt"
Copy-Item "$root\third_party\openosv\NOTICE" "$lic\OpenOSV-NOTICE.txt"
Copy-Item "$root\tracker\SAM2-LICENSE.txt" $lic
Copy-Item "$root\third_party\openosv\LICENSE" "$lic\D-FINE-LICENSE.txt"  # the same text, Apache 2.0
Copy-Item "$root\third_party\openosv\LICENSE" "$lic\DPDFNet-LICENSE.txt"  # and again
Copy-Item "$root\third_party\openosv\LICENSE" "$lic\CAMPlusPlus-LICENSE.txt"  # and again
Copy-Item "$root\third_party\silero\LICENSE" "$lic\SileroVAD-LICENSE.txt"
Copy-Item "$root\third_party\beat_this\LICENSE" "$lic\BeatThis-LICENSE.txt"
$deps = "$Build\_deps"
Copy-Item "$deps\onnxruntime_files-src\LICENSE" "$lic\ONNXRuntime-LICENSE.txt"
Copy-Item "$deps\onnxruntime_files-src\ThirdPartyNotices.txt" "$lic\ONNXRuntime-ThirdPartyNotices.txt"
Copy-Item "$deps\directml-src\LICENSE.txt" "$lic\DirectML-LICENSE.txt"
Copy-Item "$Ffmpeg\LICENSE.txt" "$lic\FFmpeg-LICENSE.txt"
Copy-Item "$root\packaging\licenses\*" $lic
Compress-Archive $out "$out.zip"
Get-Item "$out.zip"
