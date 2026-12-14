#!/usr/bin/env python3
"""Convert the game's cutscene movies from the player's disc for the PSP's hardware JPEG decoder.

MDATA1.AFS and MDATA2.AFS hold MPEG-2 video at 512x320 with ADX audio, about 6.5 Mbit/s: too much
to play as they are. Each frame becomes a JPEG (decoded by sceJpeg) and the sound becomes IMA ADPCM.

A .MOV here, little-endian:
  header (64 bytes): 'DMV1', frames, fps x 1000, width, height, audio rate, audio frame count,
                     ADPCM block bytes, index offset, then zeros
  blocks: [ADPCM block][JPEG], one pair per frame, 2048-byte aligned so reads stay on sector boundaries
  index: {u32 offset, u32 ADPCM bytes, u32 JPEG bytes} per frame

Needs ffmpeg. Usage: prepare_movies.py game.iso --output build/testroom/MOVIES [names...]
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from dmc3_image import AfsArchive, Iso9660

FFMPEG = os.environ.get("DMC3_FFMPEG") or r"C:\ffmpeg\bin\ffmpeg.exe"   # the installer names its own
# name: (archive, entry). Which is which was found by looking at them: docs/GAME_FLOW.md.
MOVIES = {
    "OPENING": ("MDATA2.AFS", 0),
    "M1_INTRO": ("MDATA2.AFS", 1),
    "M3_INTRO_A": ("MDATA2.AFS", 2),   # m02_c00, movie 320: the tower rises (Mission 2's end; the old name kept)
    "M3_INTRO_B": ("MDATA2.AFS", 3),   # m06_s00, movie 321: Lady (Mission 6's opening)
    # The other story movies by their demo ids (demo 318 + row; psp/testroom/main.c plays them where the event scripts do).
    "D322": ("MDATA2.AFS", 4),   # m07_c00: Mission 7's clear
    "D323": ("MDATA2.AFS", 5),   # m08_s00: Mission 8's opening
    "D324": ("MDATA2.AFS", 6),   # m09_s00: Mission 9's opening
    "D325": ("MDATA2.AFS", 7),   # m13_c00: Mission 13's clear
    "D327": ("MDATA2.AFS", 9),   # m14_s00: Mission 14's opening
    "D328": ("MDATA2.AFS", 10),  # m19_c00: Mission 19's clear
    "D329": ("MDATA2.AFS", 11),  # Demo Digest's last (Vergil's; 0x5e5400 entry 65)
    # The Gallery's videos (CUIDGallery's categories 4-9: the movie table 0x58e1f0's Omake0-3, dmc3_jump, LoopDemo).
    # Dolby.sfd, which CSceneBoot plays after its notice (FUN_002317d0: the movie table's entry 2).
    "DOLBY": ("MDATA1.AFS", 1),
    "GALLERY_OMAKE0": ("MDATA1.AFS", 13),
    "GALLERY_OMAKE1": ("MDATA1.AFS", 14),
    "GALLERY_OMAKE2": ("MDATA1.AFS", 15),
    "GALLERY_OMAKE3": ("MDATA1.AFS", 16),
    "GALLERY_JUMP": ("MDATA1.AFS", 17),
    "GALLERY_LOOPDEMO": ("MDATA1.AFS", 11),
    # GameOver.sfd (MDATA1's names; the movie table 0x58e1f0 entry 3, 4-7 the other languages' at entries 3-6 here):
    # "REST IN PEACE", played as the Game Over menu's End is taken (FUN_00359120).
    "GAMEOVER": ("MDATA1.AFS", 2),
}
WIDTH, HEIGHT = 480, 272       # the whole screen; sceJpeg rejects widths that aren't multiples of 16
FPS = 30
JPEG_QUALITY = 6               # ffmpeg's scale: lower is better, 2-31
AUDIO_RATE = 44100
ALIGN = 2048

STEP_TABLE = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
              97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
              724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
              4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
              18500, 20350, 22385, 24623, 27086, 29794, 32767]
INDEX_TABLE = [-1, -1, -1, -1, 2, 4, 6, 8]


def ima_encode(samples, snapshot=None):
    """samples: stereo interleaved s16. Returns one nibble per sample, left in the low nibble. snapshot: a dict with
    "at" (a sample pair): the coder's (predicted, index) per channel there are put in it, for a player that jumps."""
    out = bytearray(len(samples) // 2 + 1)
    predicted = [0, 0]
    index = [0, 0]
    snap_at = snapshot["at"] * 2 if snapshot is not None else -1
    for i, sample in enumerate(samples):
        if i == snap_at:
            snapshot["predicted"], snapshot["index"] = list(predicted), list(index)
        channel = i & 1
        step = STEP_TABLE[index[channel]]
        delta = sample - predicted[channel]
        nibble = 0
        if delta < 0:
            nibble = 8
            delta = -delta
        change = step >> 3
        if delta >= step:
            nibble |= 4
            delta -= step
            change += step
        step >>= 1
        if delta >= step:
            nibble |= 2
            delta -= step
            change += step
        step >>= 1
        if delta >= step:
            nibble |= 1
            change += step
        predicted[channel] += -change if nibble & 8 else change
        predicted[channel] = max(-32768, min(32767, predicted[channel]))
        index[channel] = max(0, min(88, index[channel] + INDEX_TABLE[nibble & 7]))
        out[i >> 1] |= nibble << (4 * channel)
    return bytes(out)


def convert(name, source, output, seconds=None, fmt=None, silent=False):
    limit = ["-t", str(seconds)] if seconds else []
    with tempfile.TemporaryDirectory() as scratch:
        scratch = Path(scratch)
        mpeg = scratch / ("movie.ipu" if fmt == "ipu" else "movie.mpg")
        given = ["-f", fmt] if fmt else []   # an IPU film (Status > File's pages) names its format
        mpeg.write_bytes(source)
        print(f"{name}: {len(source) / 1e6:.0f} MB in", flush=True)
        # The source is 4:3: fill the width and crop top and bottom evenly, as the HD Collection does.
        scale = f"scale={WIDTH}:360:flags=lanczos,crop={WIDTH}:{HEIGHT},fps={FPS}"
        subprocess.run([FFMPEG, "-y", "-hide_banner", "-loglevel", "error", *given, "-i", str(mpeg), *limit, "-an", "-vf", scale,
                        "-c:v", "mjpeg", "-q:v", str(JPEG_QUALITY), "-pix_fmt", "yuvj420p", "-f", "image2pipe",
                        str(scratch / "video.mjpeg")], check=True)
        if not silent:
            subprocess.run([FFMPEG, "-y", "-hide_banner", "-loglevel", "error", "-i", str(mpeg), *limit, "-vn", "-map", "0:a:0",
                            "-ac", "2", "-ar", str(AUDIO_RATE), "-f", "s16le", str(scratch / "audio.raw")], check=True)
        video = (scratch / "video.mjpeg").read_bytes()
        pcm = (scratch / "audio.raw").read_bytes() if not silent else None
    jpegs, at = [], 0
    while True:
        start = video.find(b"\xff\xd8", at)
        if start < 0:
            break
        end = video.find(b"\xff\xd9", start + 2)
        if end < 0:
            break
        jpegs.append(video[start:end + 2])
        at = end + 2
    frames = len(jpegs)
    if pcm is None:   # silent: as many sample pairs as its frames last
        pcm = bytes(4 * int(frames * AUDIO_RATE / FPS))
    samples = struct.unpack(f"<{len(pcm) // 2}h", pcm[:len(pcm) // 2 * 2])
    adpcm = ima_encode(samples)
    per_frame = AUDIO_RATE / FPS            # stereo sample pairs, one byte each
    with open(output, "wb") as f:
        f.write(bytes(64))
        index = []
        for i, jpeg in enumerate(jpegs):
            a = int(i * per_frame)
            b = int((i + 1) * per_frame) if i + 1 < frames else len(adpcm)
            block = adpcm[a:b]
            offset = f.tell()
            f.write(block)
            f.write(jpeg)
            f.write(bytes(-f.tell() % ALIGN))
            index.append((offset, len(block), len(jpeg)))
        index_at = f.tell()
        for row in index:
            f.write(struct.pack("<3I", *row))
        f.seek(0)
        f.write(struct.pack("<4s8I", b"DMV1", frames, FPS * 1000, WIDTH, HEIGHT, AUDIO_RATE, len(adpcm), 0, index_at))
    size = output.stat().st_size
    print(f"{name}: {frames} frames, {frames / FPS:.0f} s, {size / 1e6:.0f} MB, {size * FPS / frames / 1e3:.0f} KB/s, "
          f"biggest frame {max(len(j) for j in jpegs) // 1024} KB", flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--seconds", type=int, help="only the start of each, for quick tests")
    ap.add_argument("names", nargs="*", default=list(MOVIES))
    args = ap.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with Iso9660(args.iso) as iso:
        for name in args.names or MOVIES:
            archive, entry = MOVIES[name]
            e = AfsArchive(iso, archive).entries[entry]
            convert(name, iso.read_file(archive, e["offset"], e["size"]), args.output / f"{name}.MOV", args.seconds)


if __name__ == "__main__":
    sys.exit(main())
