#!/usr/bin/env python3
"""The audio HAL's libnbaio_mono.so, with its microphone pipe at full speed.

    patch_nbaio.py IN OUT

StreamAlsaMonoPipe's pipe is one buffer long, so it is full after every write,
"slightly above setpoint" to MonoPipe::write, which then takes 1.15 times the
sound's length for each: a recording gets 87% of the sound and silence between.
tinyalsa.cpp keeps the time already, so the pipe needn't: 1150000000 becomes
500000000 ns. And a write that finds the pipe still full tried again only
1.35 buffers later, too late for the next: 1350000000 becomes 100000000.
(Playback's writes don't block, and never get there.)
"""
import struct, sys

def ns(v):  # mov w8, #low; movk w8, #high, lsl #16
    return struct.pack("<II", 0x52800008 | (v & 0xffff) << 5, 0x72a00008 | (v >> 16) << 5)

data = open(sys.argv[1], "rb").read()
for old, new, n in (1150000000, 500000000, 1), (1350000000, 100000000, 2):
    if data.count(ns(old)) != n:
        sys.exit("not the library this was made for")
    data = data.replace(ns(old), ns(new))
open(sys.argv[2], "wb").write(data)
