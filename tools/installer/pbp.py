"""Put the XMB's pictures into an EBOOT.PBP: the published EBOOT has none (tools/build_testroom.ps1 -Publish)."""
import struct
from pathlib import Path

NAMES = ("PARAM.SFO", "ICON0.PNG", "ICON1.PMF", "PIC0.PNG", "PIC1.PNG", "SND0.AT3", "DATA.PSP", "DATA.PSAR")


def read(path: Path):
    data = Path(path).read_bytes()
    if data[:4] != b"\0PBP":
        raise ValueError(f"{path} isn't an EBOOT.PBP")
    offsets = list(struct.unpack_from("<8I", data, 8)) + [len(data)]
    return data[4:8], [data[offsets[i]:offsets[i + 1]] for i in range(8)]


def write(path: Path, version: bytes, parts):
    offsets, at = [], 40
    for p in parts:
        offsets.append(at)
        at += len(p)
    Path(path).write_bytes(b"\0PBP" + version + struct.pack("<8I", *offsets) + b"".join(parts))


def with_pictures(src: Path, dst: Path, icon0: Path = None, pic1: Path = None):
    version, parts = read(src)
    if icon0 and Path(icon0).exists():
        parts[1] = Path(icon0).read_bytes()
    if pic1 and Path(pic1).exists():
        parts[4] = Path(pic1).read_bytes()
    if parts[6][:4] != b"\x7fELF" and parts[6][:4] != b"~PSP":
        raise ValueError("the EBOOT has no executable")
    write(dst, version, parts)
    return {n: len(p) for n, p in zip(NAMES, parts)}
