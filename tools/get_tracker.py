#!/usr/bin/env python3
"""Makes the model files the app needs. For tracking it fetches SAM 2 and Meta's checkpoint, checks them, and runs
export_tracker.py. For suggesting camera moves it fetches D-FINE, and for cleaning up sound DPDFNet, both ready to use.

    pip install -r tools/tracker-requirements.txt
    python tools/get_tracker.py tracker

It downloads about 250 MB and takes about a minute. The files don't change, so once is enough.
"""
import hashlib, os, shutil, subprocess, sys, tempfile, urllib.request

CODE, COMMIT = "https://github.com/facebookresearch/sam2", "2b90b9f5ceec907a1c18123530e92e794ad901a4"
CHECKPOINT = "https://dl.fbaipublicfiles.com/segment_anything_2/092824/sam2.1_hiera_small.pt"
SHA256 = "6d1aa6f30de5c92224f8172114de081d104bbd23dd9dc5c58996f0cad5dc4d38"

FINDER = "https://huggingface.co/onnx-community/dfine_s_coco-ONNX/resolve/a3cf03147a9b86c78475139115c8ac142577352d/onnx/model.onnx"
FINDER_SHA256 = "cd8a49a945feda6d28c6304ae8ae85c2759ba1d78a5a83a22c5ce8db82ef7238"

VOICE = "https://huggingface.co/Ceva-IP/DPDFNet/resolve/dd6818d00f50c836fed43a6243ebe49116de5964/onnx/dpdfnet2_48khz_hr.onnx"
VOICE_SHA256 = "7f0575a5cec0ba4ffd8f8bd657e06d007e4ccdd955d76faab922b9d3291dc14b"


def fetch(url, sha256, path):
    with urllib.request.urlopen(url) as r, open(path, "wb") as f: shutil.copyfileobj(r, f)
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
        shutil.copy(os.path.join(code, "LICENSE"), os.path.join(out, "SAM2-LICENSE.txt"))
    fetch(FINDER, FINDER_SHA256, os.path.join(out, "dfine-s.onnx"))
    fetch(VOICE, VOICE_SHA256, os.path.join(out, "voice.onnx"))


if __name__ == "__main__":
    main()
