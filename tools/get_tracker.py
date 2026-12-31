#!/usr/bin/env python3
"""Makes the model files the app needs. For tracking it fetches SAM 2 and Meta's checkpoint, checks them, and runs
export_tracker.py. For suggesting camera moves it fetches D-FINE, for cleaning up sound DPDFNet, and for
telling voices apart CAM++, all ready to use. For slow motion it fetches RIFE and runs export_between.py.

    pip install -r tools/tracker-requirements.txt
    python tools/get_tracker.py tracker

It downloads about 270 MB and takes about a minute. The files don't change, so once is enough.
"""
import hashlib, os, shutil, subprocess, sys, tempfile, time, urllib.request, zipfile

CODE, COMMIT = "https://github.com/facebookresearch/sam2", "2b90b9f5ceec907a1c18123530e92e794ad901a4"
CHECKPOINT = "https://dl.fbaipublicfiles.com/segment_anything_2/092824/sam2.1_hiera_small.pt"
SHA256 = "6d1aa6f30de5c92224f8172114de081d104bbd23dd9dc5c58996f0cad5dc4d38"

FINDER = "https://huggingface.co/onnx-community/dfine_s_coco-ONNX/resolve/a3cf03147a9b86c78475139115c8ac142577352d/onnx/model.onnx"
FINDER_SHA256 = "cd8a49a945feda6d28c6304ae8ae85c2759ba1d78a5a83a22c5ce8db82ef7238"

VOICE = "https://huggingface.co/Ceva-IP/DPDFNet/resolve/dd6818d00f50c836fed43a6243ebe49116de5964/onnx/dpdfnet2_48khz_hr.onnx"
VOICE_SHA256 = "7f0575a5cec0ba4ffd8f8bd657e06d007e4ccdd955d76faab922b9d3291dc14b"


# The author's own copy. "Model downloads use this project's MIT license", says https://github.com/hzwer/Practical-RIFE.
BETWEEN = "https://huggingface.co/hzwer/RIFE/resolve/01fdc7e97404120c243c3ea7b427046e5dc7643e/RIFEv4.26_0921.zip"
BETWEEN_SHA256 = "1fa9b9cda3d9b8c3e301359e2595960902f97bf926c08598b0e9957a3f3f760e"

# CAM++ by the 3D-Speaker project, Apache 2.0, as converted by the sherpa-onnx project.
SPEAKERS = "https://huggingface.co/csukuangfj/speaker-embedding-models/resolve/7829dca2f727a909e19d85983779c16db91a8f98/3dspeaker_speech_campplus_sv_zh_en_16k-common_advanced.onnx"
SPEAKERS_SHA256 = "53cab20ba8f2eb2f6e2d89ecc18e88ef3222169b61b4419cbc13666744a4574b"


def fetch(url, sha256, path):
    for wait in (10, 30, 60, None):
        try:
            with urllib.request.urlopen(url) as r, open(path, "wb") as f: shutil.copyfileobj(r, f)
            break
        except OSError as e:  # a busy server; also when the connection breaks
            if wait is None: raise
            print(f"{url}: {e}. Trying again in {wait} s.", flush=True)
            time.sleep(wait)
    with open(path, "rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != sha256: sys.exit(f"{url} is not the expected file.")


def main():
    if len(sys.argv) != 2: sys.exit(__doc__)
    out = os.path.abspath(sys.argv[1])
    here = os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        code, weights = os.path.join(tmp, "sam2"), os.path.join(tmp, "sam2.1_hiera_small.pt")
        subprocess.run(["git", "init", "-q", code], check=True)
        subprocess.run(["git", "-C", code, "fetch", "-q", "--depth", "1", CODE, COMMIT], check=True)
        subprocess.run(["git", "-C", code, "checkout", "-q", "FETCH_HEAD"], check=True)
        fetch(CHECKPOINT, SHA256, weights)
        subprocess.run([sys.executable, os.path.join(here, "export_tracker.py"), weights, out], check=True,
                       env={**os.environ, "PYTHONPATH": code})
        packed, movement = os.path.join(tmp, "rife.zip"), os.path.join(tmp, "flownet.pkl")
        fetch(BETWEEN, BETWEEN_SHA256, packed)
        with zipfile.ZipFile(packed) as z, z.open("RIFEv4.26_0921/flownet.pkl") as r, open(movement, "wb") as f: shutil.copyfileobj(r, f)
        subprocess.run([sys.executable, os.path.join(here, "export_between.py"), movement, os.path.join(out, "between.onnx")], check=True)
        shutil.copy(os.path.join(code, "LICENSE"), os.path.join(out, "SAM2-LICENSE.txt"))
    fetch(FINDER, FINDER_SHA256, os.path.join(out, "dfine-s.onnx"))
    fetch(VOICE, VOICE_SHA256, os.path.join(out, "voice.onnx"))
    fetch(SPEAKERS, SPEAKERS_SHA256, os.path.join(out, "speakers.onnx"))
    # The ones that run on a graphics card.
    names = ("sam2-see", "sam2-attend", "sam2-mark", "sam2-remember", "dfine-s", "between")
    subprocess.run([sys.executable, os.path.join(here, "ready_for_cards.py"), *(os.path.join(out, n + ".onnx") for n in names)], check=True)


if __name__ == "__main__":
    main()
