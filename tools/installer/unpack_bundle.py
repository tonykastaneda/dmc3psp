"""Unpack the built installer's archive (every bundled file, and each module of its PYZ) for check_data_free --scan.

    python tools/installer/unpack_bundle.py build/installer/dmc3psp-installer.exe --out build/installer/unpacked

Run with the Python that has PyInstaller (build/installer/venv).
"""
import argparse
import shutil
from pathlib import Path

from PyInstaller.archive.readers import PKG_ITEM_PYZ, CArchiveReader


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    shutil.rmtree(a.out, ignore_errors=True)
    arch = CArchiveReader(str(a.exe))
    count = total = 0
    for name, entry in arch.toc.items():
        typecode = entry[-1]
        if typecode == PKG_ITEM_PYZ:
            pyz = arch.open_embedded_archive(name)
            for mod in pyz.toc:
                data = pyz.extract(mod, raw=True)
                if data:
                    target = a.out / "_pyz" / (mod + ".pyc")
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes(data)
                    count += 1
                    total += len(data)
            continue
        data = arch.extract(name)
        if data is None:
            continue
        target = a.out / name.replace(":", "_")
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        count += 1
        total += len(data)
    print(f"unpacked {count} files, {total:,} bytes -> {a.out}")


if __name__ == "__main__":
    main()
