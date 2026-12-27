#!/usr/bin/env python3
"""Writes a small synthetic .osv clip, so the app can be tested without camera footage.

Two fisheye HEVC tracks, a tone, and a DJI metadata track carrying a lens calibration laid out the way
the Osmo 360 II writes it (schema OQ102, Avata 360 field numbers, front lens first, lens directions
measured from the front lens).

With --motion the camera turns, tips and shakes in front of a scene that stands still, and the
metadata carries its attitude the way OpenOSV documents it. A stabilised view must then stand still.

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


IMU_RATE = 1000
LINE_NS, READOUT = 4219, 4219e-9 * SENSOR  # the picture's middle row is taken half a readout after its stamp


def attitude(t):
    """Body to world rotation of the --motion camera, t seconds into the clip. World: z up."""
    yaw = 0.7 * t + 0.05 * math.sin(2 * math.pi * 4 * t)
    pitch = 0.35 + 0.05 * math.sin(2 * math.pi * 5 * t)
    roll = 0.3 * math.sin(2 * math.pi * 0.5 * t) + 0.04 * math.cos(2 * math.pi * 6 * t)
    c, s = math.cos, math.sin
    rz = np.array([[c(yaw), -s(yaw), 0], [s(yaw), c(yaw), 0], [0, 0, 1]])
    rx = np.array([[1, 0, 0], [0, c(pitch), -s(pitch)], [0, s(pitch), c(pitch)]])
    ry = np.array([[c(roll), 0, s(roll)], [0, 1, 0], [-s(roll), 0, c(roll)]])
    return rz @ rx @ ry


def stored_quaternion(r):
    """The four floats the camera writes: world to body in the sensor's own axes (OpenOSV GEOMETRY.md)."""
    w = math.sqrt(max(0.0, 1 + np.trace(r))) / 2
    assert w > 0.1, "the test motion must stay clear of half turns"
    x, y, z = (r[2, 1] - r[1, 2]) / (4 * w), (r[0, 2] - r[2, 0]) / (4 * w), (r[1, 0] - r[0, 1]) / (4 * w)
    return z, -x, y, w


def scene(d):
    """RGB in 0..1 for unit directions (..., 3): x right, y forward, z up. World axes with --motion, else body."""
    base = 0.5 + 0.35 * d
    lon = np.degrees(np.arctan2(d[..., 0], d[..., 1]))
    lat = np.degrees(np.arcsin(np.clip(d[..., 2], -1, 1)))
    grid = (np.abs((lon + 15) % 30 - 15) < 0.6) | (np.abs((lat + 15) % 30 - 15) < 0.6)
    return np.where(grid[..., None], 1.0, base)


def with_room(d, lens):
    """What one lens sees in a patterned room: far away on the left, 0.8 m away on the right. The rear lens is darker."""
    eye = np.array([0, 0.015 if lens == "front" else -0.015, 0])  # metres
    at = d
    for _ in range(12):  # where the ray meets the wall, measured from between the lenses
        far = np.minimum(1e3, 1.6 / np.maximum(1 + at[..., :1], 1e-6))
        along = np.sum(d * eye, -1, keepdims=True)
        at = eye + d * (np.sqrt(np.maximum(0, along ** 2 + far ** 2 - np.sum(eye ** 2))) - along)
        at /= np.linalg.norm(at, axis=-1, keepdims=True)
    waves = np.sin(20 * at[..., 0] + 3) * np.sin(15 * at[..., 1] + 2) * np.sin(17 * at[..., 2] + 1)
    img = 0.45 + 0.2 * at + 0.2 * waves[..., None]
    return img if lens == "front" else img * [0.85, 0.88, 0.92]


def subject_at(t):
    """World direction of the --subject ball: from the front, over the join between the lenses, to the back."""
    lon, lat = math.radians(20 + 45 * t), math.radians(8 * math.sin(1.5 * t))
    return np.array([math.sin(lon) * math.cos(lat), math.cos(lon) * math.cos(lat), math.sin(lat)])


def with_subject(d, t):
    """The scene with a striped red ball in it, a blue one that it passes, and a post that it goes behind."""
    img = scene(d) * 0.6
    lon = np.degrees(np.arctan2(d[..., 0], d[..., 1]))
    still = np.array([math.sin(1.2) * 0.96, math.cos(1.2) * 0.96, -0.28])
    for at, colour in ((still, (0.1, 0.2, 0.9)), (subject_at(t), (0.9, 0.1, 0.1))):
        off = np.degrees(np.arccos(np.clip(d @ at, -1, 1)))
        stripe = np.abs(np.degrees(np.arcsin(np.clip(d[..., 2] - at[2], -1, 1)))) < 1.5
        img[off < 8] = 0.05
        img[off < 7.4] = colour
        img[(off < 7.4) & stripe] = (0.95, 0.9, 0.3)
    img[(np.abs(lon - 140) < 11) & (np.abs(d[..., 2]) < 0.6)] = 0.45
    return img


def travel(t):
    """World direction in which the --ride camera travels: along a road, weaving."""
    turn = 0.3 * math.sin(1.5 * t)
    return np.array([math.sin(turn), math.cos(turn), 0])


def with_road(d, t):
    """What the --ride camera passes at 9 m/s: a road between two walls, both of coloured blocks, under an empty sky."""
    steps = np.linspace(0, t, 64)
    eye = 9 * np.trapezoid([travel(s) for s in steps], steps, axis=0) if t > 0 else np.zeros(3)
    with np.errstate(divide="ignore"):
        ground, wall = np.where(d[..., 2] < 0, -1.5 / d[..., 2], np.inf), 12 / np.abs(d[..., 0] + 1e-12)
        side = np.where(d[..., 0] > 0, (12 - eye[0]) / 12, (12 + eye[0]) / 12)
    far = np.minimum(ground, wall * side)
    at = eye + d * np.minimum(far, 1e3)[..., None]
    grey = np.zeros(d.shape[:-1])
    for size in (0.4, 1.6, 6.4):  # finer blocks fade out before they get too small to film
        n = np.floor(at / size + 1e-6).astype(np.int64)
        n = (n[..., 0] * 73856093) ^ (n[..., 1] * 19349663) ^ (n[..., 2] * 83492791)
        value = ((n * 2654435761) >> 7 & 1023) / 1023 - 0.5
        grey += value * np.clip(1.5 - far * 0.04 / size, 0, 1)
    img = np.clip(0.45 + 0.35 * grey[..., None] + 0.05 * d, 0, 1)
    img[(far > 200) | (at[..., 2] > 7)] = (0.6, 0.7, 0.85)
    return img


def from_photo(photo, d):
    """The colour a 360 photo (twice as wide as high, its middle ahead) has in each direction."""
    high, wide = photo.shape[:2]
    x = (np.arctan2(d[..., 0], d[..., 1]) / (2 * np.pi) + 0.5) * wide
    y = (0.5 - np.arcsin(np.clip(d[..., 2], -1, 1)) / np.pi) * high
    return photo[np.clip(y.astype(int), 0, high - 1), x.astype(int) % wide] / 255


def fisheye(size, lens, times=None, subject=False, room=False, photo=None, ride=False):
    """Yields the picture for each time, or one still picture without times."""
    scale = size / SENSOR  # this camera never crops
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
    outside = theta > MAX_THETA + 0.01
    for t in [None] if times is None else times:
        world = d if t is None else d @ attitude(t).T
        img = with_subject(world, t) if subject else with_road(world, t) if ride else from_photo(photo, world) if photo is not None else with_room(world, lens) if room else scene(world)
        img[outside] = 0
        yield (img * 255 + 0.5).astype(np.uint8)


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


def metadata(frames, fps, motion, size):
    header = b"".join(msg(n, s.encode()) for n, s in
                      [(1, "dvtm_OQ102.proto"), (2, "02.01.20"), (5, "SYNTHETIC"), (10, "Synthetic Osmo 360 II")])
    # Real slow-motion clips write a focal length that is 17% off their own lenses. A reader must ignore it.
    clip = msg(1, header) + msg(6, f32(1, 1.17 * FX * size / SENSOR)) + msg(8, u64(1, IMU_RATE))
    if motion: clip += msg(11, u64(1, LINE_NS)) + msg(12, u64(1, SENSOR) + u64(2, SENSOR))
    stream = msg(5, msg(3, dewarp("rear")) + msg(4, dewarp("front")))
    for i in range(frames):
        stamp = 1_000_000 + int(i * 1e6 / fps)
        body = msg(1, u64(1, 2 * i + 1) + u64(2, stamp))
        if motion:
            # The readings up to the next frame, the first one 2 ms before this frame's stamp.
            first = stamp - 2000
            batch = u64(1, first) + b"".join(
                msg(3, b"".join(f32(n + 1, v) for n, v in enumerate(
                    stored_quaternion(attitude((first - 1_000_000) / 1e6 + s / IMU_RATE)))))
                for s in range(math.ceil(IMU_RATE / fps)))
            body += msg(3, msg(2, msg(1, batch)))
        frame = msg(3, body)
        yield (msg(1, clip) + msg(2, stream) if i == 0 else b"") + frame


# ---- MP4 ----
def box(kind, *parts):
    body = b"".join(parts)
    return struct.pack(">I4s", len(body) + 8, kind) + body
def full(kind, flags, *parts): return box(kind, struct.pack(">I", flags), *parts)


def add_metadata(path, frames, fps, motion, lens_size):
    data = open(path, "rb").read()
    pos, boxes = 0, []
    while pos < len(data):
        size, kind = struct.unpack(">I4s", data[pos:pos + 8])
        if size == 1: size = struct.unpack(">Q", data[pos + 8:pos + 16])[0]
        boxes.append((kind, pos, size)); pos += size
    kind, at, size = boxes[-1]
    assert kind == b"moov", "expected the index last"
    moov = data[at + 8:at + size]
    samples = list(metadata(frames, fps, motion, lens_size))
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
    ap.add_argument("--motion", action="store_true", help="a moving camera, with its motion data")
    ap.add_argument("--subject", action="store_true",
                    help="--motion, and a ball to track. Its direction in body axes goes in <out>.txt: time, x, y, z, hidden")
    ap.add_argument("--ride", action="store_true",
                    help="--motion along a road. The direction of travel in body axes goes in <out>.txt: time, x, y, z")
    ap.add_argument("--room", action="store_true", help="a still scene close enough for the lenses to disagree about it")
    ap.add_argument("--photo", help="a 360 photo to film, for pictures of the window")
    ap.add_argument("--sound", help="a sound file to use instead of a tone")
    a = ap.parse_args()
    a.motion |= a.subject or a.ride
    photo = None
    if a.photo:
        from PIL import Image
        Image.MAX_IMAGE_PIXELS = None
        photo = np.asarray(Image.open(a.photo).convert("RGB"))
    frames = round(a.seconds * a.fps)
    times = [i / a.fps + READOUT / 2 for i in range(frames)] if a.motion else None
    with tempfile.TemporaryDirectory() as tmp:
        inputs = []
        for lens in ("front", "rear"):
            raw = os.path.join(tmp, lens + ".rgb")
            with open(raw, "wb") as f:
                for img in fisheye(a.size, lens, times, a.subject, a.room, photo, a.ride): img.tofile(f)
            inputs += [*([] if a.motion else ["-stream_loop", "-1"]), "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{a.size}x{a.size}",
                       "-framerate", str(a.fps), "-i", raw]
        subprocess.run(["ffmpeg", "-v", "error", "-y", *inputs,
                        *(["-i", a.sound] if a.sound else ["-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000"]), "-map", "0:v", "-map", "1:v", "-map", "2:a",
                        "-frames:v", str(frames), "-t", str(a.seconds),
                        "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p10le",
                        "-c:v", "libx265", "-preset", "ultrafast", "-crf", "12",
                        "-x265-params", f"log-level=error:keyint={int(a.fps)}:bframes=0:colorprim=bt709:transfer=bt709:colormatrix=bt709",
                        "-tag:v", "hvc1", "-c:a", "aac", "-ac", "2", "-f", "mp4", a.out], check=True)
    add_metadata(a.out, frames, a.fps, a.motion, a.size)
    if a.ride:
        with open(a.out + ".txt", "w") as f:
            for i, t in enumerate(times): print(i / a.fps, *(travel(t) @ attitude(t)), file=f)
    if a.subject:
        with open(a.out + ".txt", "w") as f:
            for i, t in enumerate(times):
                x, y, z = subject_at(t) @ attitude(t)
                print(i / a.fps, x, y, z, int(abs(20 + 45 * t - 140) < 11 + 4), file=f)


if __name__ == "__main__":
    main()
