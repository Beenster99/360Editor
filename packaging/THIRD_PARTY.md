# Open-source parts of 360Editor

| Part | Used for | Licence | Source |
| --- | --- | --- | --- |
| OpenOSV | Reading .osv files, lens calibration and D-Log M colour | Apache 2.0 | https://github.com/biancasutcliffecode/OpenOSV |
| FFmpeg 8.1 (LGPL build by BtbN) | Decoding and encoding video and sound | LGPL 3.0 | https://github.com/FFmpeg/FFmpeg, https://github.com/BtbN/FFmpeg-Builds |
| Qt 6.8.3 | Interface | LGPL 3.0 | https://download.qt.io/official_releases/qt/6.8/6.8.3/ |
| SAM 2.1 small, by Meta | Tracking a subject | Apache 2.0 | https://github.com/facebookresearch/sam2 |
| D-FINE small, by Peng and others | Finding people, vehicles and animals | Apache 2.0 | https://github.com/Peterande/D-FINE |
| RIFE 4.26, by Huang and others | Making frames for slow motion | MIT | https://github.com/hzwer/Practical-RIFE |
| Silero VAD 6.3 | Finding speech | MIT | https://github.com/snakers4/silero-vad |
| Beat This! small, by Foscarin, Schlüter and Widmer | Finding the beat of music | MIT | https://github.com/CPJKU/beat_this |
| DPDFNet 2 at 48 kHz, by Ceva | Telling voices from noise | Apache 2.0 | https://github.com/ceva-ip/DPDFNet |
| CAM++, by the 3D-Speaker project, converted by the sherpa-onnx project | Telling two voices apart | Apache 2.0 | https://github.com/modelscope/3D-Speaker |
| Parakeet TDT 0.6B v2, by NVIDIA, converted by the sherpa-onnx project. Not in this folder: downloaded when you ask for it | Writing down what is said | CC BY 4.0 | https://huggingface.co/nvidia/parakeet-tdt-0.6b-v2, https://huggingface.co/csukuangfj/sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8 |
| ONNX Runtime 1.24.4 | Running these models | MIT | https://github.com/microsoft/onnxruntime |
| DirectML 1.15.4 | Running it on the graphics card | Microsoft Software License | https://www.nuget.org/packages/Microsoft.AI.DirectML/1.15.4 |
| spdlog | Logging | MIT | https://github.com/gabime/spdlog |
| JSON for Modern C++ | Metadata output | MIT | https://github.com/nlohmann/json |

The scenery in the help's pictures is "Simon's Town Road" and "Cape Hill" by Greg Zaal, from Poly Haven (CC0): https://polyhaven.com

FFmpeg and Qt are separate DLL files beside the program. You may replace them with your own builds.

360Editor is not affiliated with or endorsed by DJI. DJI and Osmo are trademarks of SZ DJI Technology Co., Ltd.
