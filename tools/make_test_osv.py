#!/usr/bin/env python3
"""Writes a small synthetic .osv clip, so the app can be tested without camera footage.

Two fisheye HEVC tracks, a tone, and a DJI metadata track carrying a lens calibration laid out the way
the Osmo 360 II writes it (schema OQ102, Avata 360 field numbers, front lens first, lens directions
measured from the front lens).

The scene is a sphere whose colour depends only on direction (see `scene`), so a test can render any
view and know what it must look like. It proves our maths agrees with itself; it cannot prove that
the format notes are right. Only a real clip can do that.

Needs numpy, and ffmpeg with libx265.
"""
import argparse, math, os, struct, subprocess, tempfile
import numpy as np

SENSOR = 3840
FX = 1050.34
K = [0.0582, -0.00405, 0.00459, -0.00474, 0.00071]
MAX_THETA = math.radians(97.59)
CENTRES = {"front": (1922.0, 1917.0), "rear": (1915.0, 1924.0)}


def scene(d):
    """RGB in 0..1 for unit directions (..., 3) in body axes: x right, y forward, z up."""
    base = 0.5 + 0.35 * d
    lon = np.degrees(np.arctan2(d[..., 0], d[..., 1]))
    lat = np.degrees(np.arcsin(np.clip(d[..., 2], -1, 1)))
    grid = (np.abs((lon + 15) % 30 - 15) < 0.6) | (np.abs((lat + 15) % 30 - 15) < 0.6)
    return np.where(grid[..., None], 1.0, base)


def fisheye(size, lens):
    scale = 1.0 if size == SENSOR else size / 3776.0  # same rule as the reader
    cx, cy = (size / 2 + (c - SENSOR / 2) * scale for c in CENTRES[lens])
    y, x = np.mgrid[0:size, 0:size].astype(np.float64) + 0.5
    x, y = (x - cx) / (FX * scale), (y - cy) / (FX * scale)
    r = np.hypot(x, y)
    t = np.linspace(0, math.radians(110), 8192)
    td = t * (1 + sum(k * t ** (2 * i + 2) for i, k in enumerate(K)))
    theta = np.interp(r, td, t)
    s = np.sin(theta) / np.maximum(r, 1e-9)
    lx, ly, lz = x * s, y * s, np.cos(theta)
    front = np.stack([lx, lz, -ly], -1)
    d = front if lens == "front" else front * [-1, -1, 1]
    img = scene(d)
    img[theta > MAX_THETA + 0.01] = 0
    return (img * 255 + 0.5).astype(np.uint8)


# ---- protobuf ----
def varint(n):
    out = bytearray()
    while True:
        out.append(n & 127 | (128 if n > 127 else 0)); n >>= 7
        if not n: return bytes(out)
def msg(n, body): return varint(n << 3 | 2) + varint(len(body)) + body
def f32(n, v): return varint(n << 3 | 5) + struct.pack("<f", v)
def u64(n, v): return varint(n << 3) + varint(v)


def dewarp(lens):
    cx, cy = CENTRES[lens]
    b = f32(1, FX) + f32(2, FX) + f32(3, cx) + f32(4, cy)
    b += b"".join(f32(5 + i, K[i]) for i in range(4)) + f32(10, SENSOR) + f32(11, SENSOR)
    b += f32(12, 0.0 if lens == "front" else 180.0) + f32(13, 0.0) + f32(14, 0.0)
    return b + f32(15, K[4]) + f32(24, 8.0)


def metadata(frames, fps):
    header = b"".join(msg(n, s.encode()) for n, s in
                      [(1, "dvtm_OQ102.proto"), (2, "02.01.20"), (5, "SYNTHETIC"), (10, "Synthetic Osmo 360 II")])
    clip = msg(1, header) + msg(8, u64(1, 1000))
    stream = msg(5, msg(3, dewarp("rear")) + msg(4, dewarp("front")))
    for i in range(frames):
        frame = msg(3, msg(1, u64(1, 2 * i + 1) + u64(2, 1_000_000 + int(i * 1e6 / fps))))
        yield (msg(1, clip) + msg(2, stream) if i == 0 else b"") + frame


# ---- MP4 ----
def box(kind, *parts):
    body = b"".join(parts)
    return struct.pack(">I4s", len(body) + 8, kind) + body
def full(kind, flags, *parts): return box(kind, struct.pack(">I", flags), *parts)


def add_metadata(path, frames, fps):
    data = open(path, "rb").read()
    pos, boxes = 0, []
    while pos < len(data):
        size, kind = struct.unpack(">I4s", data[pos:pos + 8])
        if size == 1: size = struct.unpack(">Q", data[pos + 8:pos + 16])[0]
        boxes.append((kind, pos, size)); pos += size
    kind, at, size = boxes[-1]
    assert kind == b"moov", "expected the index last"
    moov = data[at + 8:at + size]
    samples = list(metadata(frames, fps))
    first = at + 8
    offsets = np.cumsum([first] + [len(s) for s in samples[:-1]]).tolist()
    delta = round(90000 / fps); total = delta * frames
    matrix = struct.pack(">9I", 0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000)
    stbl = box(b"stbl",
               full(b"stsd", 0, struct.pack(">I", 1), box(b"djmd", bytes(6), struct.pack(">H", 1))),
               full(b"stts", 0, struct.pack(">III", 1, frames, delta)),
               full(b"stsc", 0, struct.pack(">IIII", 1, 1, 1, 1)),
               full(b"stsz", 0, struct.pack(">II", 0, frames), *(struct.pack(">I", len(s)) for s in samples)),
               full(b"stco", 0, struct.pack(">I", frames), *(struct.pack(">I", o) for o in offsets)))
    trak = box(b"trak",
               full(b"tkhd", 1, struct.pack(">IIIII", 0, 0, 90, 0, total // 90), bytes(16), matrix, bytes(8)),
               box(b"mdia", full(b"mdhd", 0, struct.pack(">IIIIHH", 0, 0, 90000, total, 0x55C4, 0)),
                   full(b"hdlr", 0, bytes(4), b"meta", bytes(12), b"CAM meta\0"),
                   box(b"minf", full(b"nmhd", 0),
                       box(b"dinf", full(b"dref", 0, struct.pack(">I", 1), full(b"url ", 1))), stbl)))
    with open(path, "wb") as f:
        f.write(data[:at] + box(b"mdat", *samples) + box(b"moov", moov, trak))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--size", type=int, default=960, help="pixels per side of one lens picture")
    ap.add_argument("--seconds", type=float, default=3)
    ap.add_argument("--fps", type=float, default=30)
    a = ap.parse_args()
    frames = round(a.seconds * a.fps)
    with tempfile.TemporaryDirectory() as tmp:
        inputs = []
        for lens in ("front", "rear"):
            raw = os.path.join(tmp, lens + ".rgb")
            fisheye(a.size, lens).tofile(raw)
            inputs += ["-stream_loop", "-1", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{a.size}x{a.size}",
                       "-framerate", str(a.fps), "-i", raw]
        subprocess.run(["ffmpeg", "-v", "error", "-y", *inputs, "-f", "lavfi", "-i",
                        "sine=frequency=440:sample_rate=48000", "-map", "0:v", "-map", "1:v", "-map", "2:a",
                        "-frames:v", str(frames), "-t", str(a.seconds),
                        "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p10le",
                        "-c:v", "libx265", "-preset", "ultrafast", "-crf", "12",
                        "-x265-params", f"log-level=error:keyint={int(a.fps)}:bframes=0:colorprim=bt709:transfer=bt709:colormatrix=bt709",
                        "-tag:v", "hvc1", "-c:a", "aac", "-ac", "2", "-f", "mp4", a.out], check=True)
    add_metadata(a.out, frames, a.fps)


if __name__ == "__main__":
    main()
