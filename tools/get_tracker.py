#!/usr/bin/env python3
"""Makes the tracker's model files: fetches SAM 2 and Meta's checkpoint, checks them, and runs export_tracker.py.

    pip install -r tools/tracker-requirements.txt
    python tools/get_tracker.py tracker

It downloads about 200 MB and takes about a minute. The files don't change, so once is enough.
"""
import hashlib, os, shutil, subprocess, sys, tempfile, urllib.request

CODE, COMMIT = "https://github.com/facebookresearch/sam2", "2b90b9f5ceec907a1c18123530e92e794ad901a4"
CHECKPOINT = "https://dl.fbaipublicfiles.com/segment_anything_2/092824/sam2.1_hiera_small.pt"
SHA256 = "6d1aa6f30de5c92224f8172114de081d104bbd23dd9dc5c58996f0cad5dc4d38"


def main():
    if len(sys.argv) != 2: sys.exit(__doc__)
    out = os.path.abspath(sys.argv[1])
    here = os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        code, weights = os.path.join(tmp, "sam2"), os.path.join(tmp, "sam2.1_hiera_small.pt")
        subprocess.run(["git", "init", "-q", code], check=True)
        subprocess.run(["git", "-C", code, "fetch", "-q", "--depth", "1", CODE, COMMIT], check=True)
        subprocess.run(["git", "-C", code, "checkout", "-q", "FETCH_HEAD"], check=True)
        with urllib.request.urlopen(CHECKPOINT) as r, open(weights, "wb") as f: shutil.copyfileobj(r, f)
        with open(weights, "rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != SHA256: sys.exit("The checkpoint is not the expected file.")
        subprocess.run([sys.executable, os.path.join(here, "export_tracker.py"), weights, out], check=True,
                       env={**os.environ, "PYTHONPATH": code})
        shutil.copy(os.path.join(code, "LICENSE"), os.path.join(out, "SAM2-LICENSE.txt"))


if __name__ == "__main__":
    main()
