#!/usr/bin/env python3
"""Make a copy of a base UPT whose only difference is a new kernel (xImage).

    swap_base_kernel.py BASE_UPT XIMAGE OUT_UPT

The rootfs chunks and every other file are copied byte for byte. Only the kernel chunks,
its md5 chain and the kernel's img_size and img_md5 in ota_update.in change.
"""
from __future__ import annotations

import argparse
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import build_r1_base_v2 as base_builder  # noqa: E402

UIMAGE_MAGIC = 0x27051956
IH_ARCH_MIPS = 5
IH_TYPE_KERNEL = 2
KERNEL_FILE = re.compile(r"xImage\.[0-9]{4}\.[0-9a-f]{32}|ota_md5_xImage\.[0-9a-f]{32}")


def fail(message: str):
    raise SystemExit(f"swap_base_kernel: {message}")


def check_uimage(path: pathlib.Path):
    """Exit unless path is a legacy U-Boot MIPS kernel image with valid header and data CRCs."""
    data = path.read_bytes()
    if len(data) < 64:
        fail(f"{path} is too short for a U-Boot image")
    magic, hcrc, _time, size, _load, _entry, dcrc = struct.unpack(">7I", data[:28])
    arch, itype = data[29], data[30]
    header = data[:4] + b"\0\0\0\0" + data[8:64]
    if magic != UIMAGE_MAGIC:
        fail(f"{path} is not a legacy U-Boot image (bad magic)")
    if zlib.crc32(header) != hcrc:
        fail(f"{path}: header CRC mismatch")
    if size != len(data) - 64:
        fail(f"{path}: data size {size} does not match file size {len(data) - 64}")
    if zlib.crc32(data[64:]) != dcrc:
        fail(f"{path}: data CRC mismatch")
    if itype != IH_TYPE_KERNEL or arch != IH_ARCH_MIPS:
        fail(f"{path}: not a MIPS kernel image (type {itype}, arch {arch})")


def extract(upt: pathlib.Path, dest: pathlib.Path) -> pathlib.Path:
    base_builder.run("7z", "x", "-y", f"-o{dest}", upt, stdout=subprocess.DEVNULL)
    return dest


def rewrite_ota_update(path: pathlib.Path, size: int, md5: str):
    """Set img_size and img_md5 in the kernel section only; each must be found exactly once."""
    lines = path.read_text().splitlines(keepends=True)
    kernel_at = [i for i, line in enumerate(lines) if line.strip() == "img_type=kernel"]
    if len(kernel_at) != 1:
        fail(f"ota_update.in has {len(kernel_at)} kernel sections, expected 1")
    end = next((i for i in range(kernel_at[0] + 1, len(lines)) if lines[i].startswith("img_type=")), len(lines))
    for key, value in (("img_size", size), ("img_md5", md5)):
        hits = [i for i in range(kernel_at[0], end) if lines[i].startswith(key + "=")]
        if len(hits) != 1:
            fail(f"ota_update.in kernel section has {len(hits)} {key} lines, expected 1")
        lines[hits[0]] = f"{key}={value}\n"
    path.write_text("".join(lines))


def files(root: pathlib.Path) -> dict:
    return {p.relative_to(root).as_posix(): p for p in sorted(root.rglob("*")) if p.is_file()}


def verify(base_iso: pathlib.Path, out_iso: pathlib.Path, ximage: pathlib.Path):
    old, new = files(base_iso), files(out_iso)
    old_other = {k: v for k, v in old.items() if not KERNEL_FILE.fullmatch(v.name)}
    new_other = {k: v for k, v in new.items() if not KERNEL_FILE.fullmatch(v.name)}
    if old_other.keys() != new_other.keys():
        fail("the output has a different set of non-kernel files than the base")
    changed = [k for k in old_other if old_other[k].read_bytes() != new_other[k].read_bytes()]
    if changed != ["ota_v0/ota_update.in"]:
        fail(f"unexpected changed files: {changed}")
    rootfs = [k for k in old_other if "rootfs.squashfs." in k]
    if not rootfs:
        fail("no rootfs chunks found to compare")
    chunks = [v for k, v in new.items() if re.fullmatch(r"xImage\.[0-9]{4}\.[0-9a-f]{32}", v.name)]
    if b"".join(p.read_bytes() for p in sorted(chunks, key=lambda p: p.name)) != ximage.read_bytes():
        fail("the output's kernel chunks do not reassemble to XIMAGE")
    print(f"verified: {len(old_other)} non-kernel files match the base ({len(rootfs)} rootfs chunks), "
          f"only ota_update.in differs, {len(chunks)} kernel chunks reassemble to XIMAGE")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("base_upt", type=pathlib.Path)
    ap.add_argument("ximage", type=pathlib.Path)
    ap.add_argument("out_upt", type=pathlib.Path)
    args = ap.parse_args()
    for tool in ("7z", "genisoimage"):
        if not shutil.which(tool):
            fail(f"required command is unavailable: {tool}")
    check_uimage(args.ximage)
    out = args.out_upt.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent, prefix=".swap-kernel.") as tmp:
        work = pathlib.Path(tmp)
        iso = extract(args.base_upt, work / "iso")
        ota = iso / "ota_v0"
        if not ota.is_dir():
            fail(f"{args.base_upt} has no ota_v0 directory")
        old = [p for p in ota.iterdir() if KERNEL_FILE.fullmatch(p.name)]
        if not any(p.name.startswith("xImage.") for p in old):
            fail(f"{args.base_upt} has no xImage chunks")
        for p in old:
            p.unlink()
        size, md5 = base_builder.pack_image(args.ximage, "xImage", ota)
        rewrite_ota_update(ota / "ota_update.in", size, md5)
        staged = work / "new.upt"
        base_builder.write_iso(iso, staged)
        verify(extract(args.base_upt, work / "base_chk"), extract(staged, work / "out_chk"), args.ximage)
        shutil.move(staged, out)
    print(f"Created {out} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
