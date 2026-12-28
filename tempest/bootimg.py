#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 revi026 (Tempest kernel)
"""Minimal Android boot image (header v0) unpack/repack, stdlib only.

For the boot image of the Galaxy J7 Prime (kernel + ramdisk + device trees, page 2048).
Pure data processing: reads/writes files, never touches a device.

  bootimg.py unpack IMG OUTDIR
  bootimg.py repack OUTDIR [--kernel Image] [--dt dt.img] [--ramdisk FILE] --out NEW.img
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

MAGIC = b"ANDROID!"
HDR = struct.Struct("<8s10I16s512s32s1024s")  # 1632 bytes


def align(n, page):
    return (n + page - 1) // page * page


def parse(data):
    (magic, ksz, kaddr, rsz, raddr, ssz, saddr, taddr, page, dtsz, osv,
     name, cmdline, bid, extra) = HDR.unpack_from(data, 0)
    if magic != MAGIC:
        raise SystemExit("not an Android boot image")
    koff = page
    roff = koff + align(ksz, page)
    soff = roff + align(rsz, page)
    doff = soff + align(ssz, page)
    end = doff + align(dtsz, page)
    return dict(
        kernel_size=ksz, kernel_addr=kaddr, ramdisk_size=rsz, ramdisk_addr=raddr,
        second_size=ssz, second_addr=saddr, tags_addr=taddr, page_size=page,
        dt_size=dtsz, os_version=osv, name=name, cmdline=cmdline, id=bid,
        extra_cmdline=extra, koff=koff, roff=roff, soff=soff, doff=doff, end=end,
        file_size=len(data), tail=len(data) - end,
    )


def image_id(kernel, ramdisk, second, dt):
    h = hashlib.sha1()
    for blob in (kernel, ramdisk, second):
        h.update(blob)
        h.update(struct.pack("<I", len(blob)))
    if dt:
        h.update(dt)
        h.update(struct.pack("<I", len(dt)))
    return h.digest().ljust(32, b"\0")


def build(meta, kernel, ramdisk, second, dt, tail=b""):
    page = meta["page_size"]
    hdr = HDR.pack(
        MAGIC, len(kernel), meta["kernel_addr"], len(ramdisk), meta["ramdisk_addr"],
        len(second), meta["second_addr"], meta["tags_addr"], page, len(dt),
        meta["os_version"], meta["name"], meta["cmdline"],
        image_id(kernel, ramdisk, second, dt), meta["extra_cmdline"],
    )
    out = bytearray(hdr.ljust(page, b"\0"))
    for blob in (kernel, ramdisk, second, dt):
        out += blob
        out += b"\0" * (align(len(blob), page) - len(blob))
    out += tail
    return bytes(out)


def cmd_unpack(a):
    data = Path(a.img).read_bytes()
    m = parse(data)
    o = Path(a.outdir)
    o.mkdir(parents=True, exist_ok=False)
    (o / "kernel").write_bytes(data[m["koff"]:m["koff"] + m["kernel_size"]])
    (o / "ramdisk").write_bytes(data[m["roff"]:m["roff"] + m["ramdisk_size"]])
    (o / "second").write_bytes(data[m["soff"]:m["soff"] + m["second_size"]])
    (o / "dt").write_bytes(data[m["doff"]:m["doff"] + m["dt_size"]])
    (o / "tail").write_bytes(data[m["end"]:])
    stored_id = m["id"]
    meta = {k: (v.hex() if isinstance(v, bytes) else v) for k, v in m.items()}
    meta["id_matches_sha1"] = stored_id == image_id(
        (o / "kernel").read_bytes(), (o / "ramdisk").read_bytes(),
        (o / "second").read_bytes(), (o / "dt").read_bytes())
    (o / "meta.json").write_text(json.dumps(meta, indent=1))
    print(json.dumps({k: meta[k] for k in ("kernel_size", "ramdisk_size", "second_size", "dt_size",
                                           "page_size", "tail", "id_matches_sha1")}))


def cmd_repack(a):
    d = Path(a.dir)
    meta = json.loads((d / "meta.json").read_text())
    for k in ("name", "cmdline", "id", "extra_cmdline"):
        meta[k] = bytes.fromhex(meta[k])
    kernel = Path(a.kernel).read_bytes() if a.kernel else (d / "kernel").read_bytes()
    ramdisk = Path(a.ramdisk).read_bytes() if a.ramdisk else (d / "ramdisk").read_bytes()
    dt = Path(a.dt).read_bytes() if a.dt else (d / "dt").read_bytes()
    second = (d / "second").read_bytes()
    tail = (d / "tail").read_bytes()
    img = build(meta, kernel, ramdisk, second, dt, tail)
    Path(a.out).write_bytes(img)
    print(f"wrote {a.out} ({len(img)} bytes) sha256={hashlib.sha256(img).hexdigest()}")


def main():
    p = argparse.ArgumentParser()
    s = p.add_subparsers(dest="c", required=True)
    u = s.add_parser("unpack"); u.add_argument("img"); u.add_argument("outdir"); u.set_defaults(f=cmd_unpack)
    r = s.add_parser("repack"); r.add_argument("dir")
    r.add_argument("--kernel"); r.add_argument("--ramdisk"); r.add_argument("--dt")
    r.add_argument("--out", required=True); r.set_defaults(f=cmd_repack)
    a = p.parse_args()
    a.f(a)


if __name__ == "__main__":
    main()
