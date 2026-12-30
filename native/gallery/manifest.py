"""The image's binary AndroidManifest.xml with a theme for GalleryActivity (it
has none of its own, and the app's is dark: a black window while it starts)."""
import struct

ATTR_THEME = 0x01010000


def edit(m, activity, theme):
    u16 = lambda o: struct.unpack_from('<H', m, o)[0]
    u32 = lambda o: struct.unpack_from('<I', m, o)[0]
    m = bytearray(m)
    pool = 8
    count, flags, start = u32(pool + 8), u32(pool + 16), u32(pool + 20)

    def string(i):
        o = pool + start + u32(pool + 28 + 4 * i)
        if flags & 0x100:
            assert not (m[o] | m[o + 1]) & 0x80
            return m[o + 2:o + 2 + m[o + 1]].decode()
        return m[o + 2:o + 2 + 2 * u16(o)].decode('utf-16le')

    ids = pool + u32(pool + 4)
    assert u16(ids) == 0x180  # the attributes' resource ids, by name
    names = [u32(o) for o in range(ids + 8, ids + u32(ids + 4), 4)]
    name = names.index(ATTR_THEME)
    o = ids + u32(ids + 4)
    while o < len(m):
        if u16(o) == 0x102 and string(u32(o + 20)) == 'activity':
            first, n = o + 16 + u16(o + 24), u16(o + 28)
            attrs = [struct.unpack_from('<IIIHBBI', m, first + 20 * i) for i in range(n)]
            if any(a[6] < count and a[5] == 3 and string(a[6]) == activity for a in attrs):
                assert not any(a[1] == name for a in attrs)
                assert u16(o + 30) == u16(o + 32) == u16(o + 34) == 0
                # attributes are in the order of their ids, and theme's is the lowest
                m[first:first] = struct.pack('<IIIHBBI', attrs[0][0], name, 0xffffffff, 8, 0, 1, theme)
                struct.pack_into('<H', m, o + 28, n + 1)
                struct.pack_into('<I', m, o + 4, u32(o + 4) + 20)
                struct.pack_into('<I', m, 4, len(m))
                return bytes(m)
        o += u32(o + 4)
    raise SystemExit('no ' + activity)
