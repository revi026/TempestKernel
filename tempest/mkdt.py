#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 revi026 (Tempest kernel)
"""mkdt.py OUT.img REV00.dtb REV01.dtb REV02.dtb : Samsung's container (DTBH, version 2) with the device trees of the Galaxy J7 Prime.
The bootloader takes the tree of its board revision; the last one also serves every later revision."""
import struct, sys
CHIP, PLATFORM, SUBTYPE, SPACE, PAGE = 0x1EBE, 0x50A6, 0x217584DA, 0x20, 2048      # Exynos 7870, as in Samsung's own images
out, dtbs = sys.argv[1], [open(p, 'rb').read() for p in sys.argv[2:]]
assert dtbs and all(b[:4] == b'\xd0\x0d\xfe\xed' for b in dtbs), 'no device trees'
pad = lambda b: b.ljust(-(-len(b) // PAGE) * PAGE, b'\0'); head = struct.pack('<4sII', b'DTBH', 2, len(dtbs)); body = b''
for i, b in enumerate(dtbs):
    p = pad(b); head += struct.pack('<8I', CHIP, PLATFORM, SUBTYPE, i, 255 if i == len(dtbs) - 1 else i, PAGE + len(body), len(p), SPACE); body += p
open(out, 'wb').write(pad(head + struct.pack('<I', 0)) + body); print(out, PAGE + len(body), 'bytes,', len(dtbs), 'device trees')
