#!/usr/bin/env python3
"""Fetches the speech reader (NVIDIA Parakeet TDT 0.6B v2, CC BY 4.0), for the tests and for a computer without internet.
The app fetches the same files itself when someone asks for it; src/words/ReaderFiles.cpp has the same list.

    python tools/get_speech_reader.py speech-reader

It downloads 661 MB. Point E360_WORDS_DIR at the folder, or put it beside the program under the name `speech`.
"""
import hashlib, os, shutil, sys, urllib.request

FROM = "https://huggingface.co/csukuangfj/sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8/resolve/c71fb9dd741f3f98f5149db796c59affd29341f3/"
FILES = {
    "encoder.int8.onnx": "928beda4b0aeebed5f577a60d7047a798228073fc3d32782ed3e7526f5760353",
    "decoder.int8.onnx": "4d097bae3bac5c96018d5293ba39f1b657296102b142affda40378f38b020f41",
    "joiner.int8.onnx": "77a29f3e5ac7d37074e0af465391b80f314015d5b97f0f90c6c7767f1d56f428",
    "tokens.txt": "ec182b70dd42113aff6c5372c75cac58c952443eb22322f57bbd7f53977d497d",
}


def right(path, sha256):
    if not os.path.exists(path): return False
    with open(path, "rb") as f: return hashlib.file_digest(f, "sha256").hexdigest() == sha256


def main():
    if len(sys.argv) != 2: sys.exit(__doc__)
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, sha256 in FILES.items():
        path = os.path.join(sys.argv[1], name)
        if right(path, sha256): continue
        with urllib.request.urlopen(FROM + name) as r, open(path, "wb") as f: shutil.copyfileobj(r, f)
        if not right(path, sha256): sys.exit(f"{name} is not the expected file.")


if __name__ == "__main__":
    main()
