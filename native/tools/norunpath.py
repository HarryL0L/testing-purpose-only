#!/usr/bin/env python3
"""Take the library search path (DT_RUNPATH, DT_RPATH) out of a 64-bit library, in place.

    python3 norunpath.py LIB.so...

A driver built in Termux looks for its libraries in Termux's folder first. In Android 17
that is another app's folder, and the driver is loaded into system_server and every app.
"""
import struct
import sys

for path in sys.argv[1:]:
    d = bytearray(open(path, "rb").read())
    assert d[:6] == b"\x7fELF\x02\x01", path
    off, = struct.unpack_from("<Q", d, 32)
    size, n = struct.unpack_from("<HH", d, 54)
    for i in range(n):
        p = off + i * size
        if struct.unpack_from("<I", d, p)[0] != 2:  # PT_DYNAMIC
            continue
        at, = struct.unpack_from("<Q", d, p + 8)
        length, = struct.unpack_from("<Q", d, p + 32)
        all_ = [struct.unpack_from("<qQ", d, at + k) for k in range(0, length, 16)]
        kept = [e for e in all_ if e[0] not in (15, 29)]
        for k, e in enumerate(kept + [(0, 0)] * (len(all_) - len(kept))):
            struct.pack_into("<qQ", d, at + 16 * k, *e)
        print("%s: %d taken out" % (path, len(all_) - len(kept)))
    open(path, "wb").write(d)
