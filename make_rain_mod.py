#!/usr/bin/env python3
"""Makes a small mod for Pokémon Legends: Z-A that lets it rain everywhere, in any weather, from the player's own game files.
For testing the rain's particles only. No game data is in this file; the game files are only read.

    python3 make_rain_mod.py <extracted folder> <mod folder> [ooz library]

  extracted folder  the data folder's "extracted" (with romfs.bin in it), or the romfs.bin itself
  mod folder        what to write, for example <data folder>/mods/rainy   (delete that folder to end the rain)
  ooz library       only if it isn't found by itself, see below

Needs Python 3.8 or later and nothing else, but for ONE thing: the game's files are packed with Oodle, and neither Python nor
SteamOS has a decompressor for that. The release brings one, for its own button icons: libooz.so in its zaprompts folder
(Windows: zaprompts\\_internal\\ooz.dll). On Linux that is inside the AppImage. Take it out first, in the folder this is run in:

    ./<the release>.AppImage --appimage-extract 'usr/bin/zaprompts/*'

That writes squashfs-root/usr/bin/zaprompts, where this finds it (as it does beside the program on Windows). If it says it found
none, give the path as the third argument.
"""
import ctypes, mmap, os, struct, sys

GROUND = 'world/ik_data/field/weather/ground_effect/ground_effect_array.bin'  # what falls to the ground in which weather
RAIN = 'ik_effect/data/field/weather/et001/et001_rain_wide_range.ptcl'        # the rain itself
UNDER = 'ik_effect/data/field/weather/et001/et001_rain_under.ptcl'            # the drops' splashes: the rain takes their place


def fnv(s):  # (how the game names its files)
    h = 0xCBF29CE484222645
    for c in s.encode(): h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


class FB:  # flatbuffers, just what the tables here need
    def __init__(s, m): s.m = m
    def u32(s, p): return struct.unpack_from('<I', s.m, p)[0]
    def u64(s, p): return struct.unpack_from('<Q', s.m, p)[0]
    def table(s, p):
        vt = p - struct.unpack_from('<i', s.m, p)[0]
        out = []
        for i in range((struct.unpack_from('<H', s.m, vt)[0] - 4) // 2):
            o = struct.unpack_from('<H', s.m, vt + 4 + 2 * i)[0]
            out.append(p + o if o else None)
        return out
    def vec(s, fp):
        v = fp + s.u32(fp)
        return s.u32(v), v + 4


def open_pack(romfs):
    """arc/data.trpfs out of romfs.bin"""
    with open(romfs, 'rb') as f: img = memoryview(mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ))
    h = struct.unpack_from('<10Q', img, 0)
    fm, data, o = img[h[7]:h[7] + h[8]], h[9], 0
    while o + 0x20 <= len(fm):
        _, _, off, size, _, nl = struct.unpack_from('<IIQQII', fm, o)
        if bytes(fm[o + 0x20:o + 0x20 + nl]) == b'data.trpfs': return img[data + off:data + off + size]
        o += 0x20 + ((nl + 3) & ~3)
    sys.exit('error: %s: no data.trpfs in it' % romfs)


def find_ooz(near):
    names, seen = ('ooz.dll',) if os.name == 'nt' else ('libooz.so', 'libooz.dylib'), set()
    for d in near:
        d = os.path.abspath(d)
        for _ in range(4):  # (the folder itself and three above it)
            for sub in [os.path.join(a, *b) for a in ('', 'app', os.path.join('squashfs-root', 'usr', 'bin')) for b in ((), ('zaprompts',), ('zaprompts', '_internal'))]:
                for n in names:
                    p = os.path.join(d, sub, n)
                    if p not in seen and os.path.isfile(p): return p
                    seen.add(p)
            d = os.path.dirname(d)
    return None


def main():
    if len(sys.argv) not in (3, 4): sys.exit(__doc__)
    src, out = sys.argv[1:3]
    romfs = os.path.join(src, 'romfs.bin') if os.path.isdir(src) else src
    if not os.path.isfile(romfs): sys.exit('error: no romfs.bin in %s' % src)
    lib = sys.argv[3] if len(sys.argv) == 4 else find_ooz([os.path.dirname(os.path.abspath(romfs)), out, os.getcwd(), os.path.dirname(os.path.abspath(__file__))])
    if not lib: sys.exit('error: no ooz library found (libooz.so): see the head of this file, or give it as the third argument')
    ooz = ctypes.CDLL(os.path.abspath(lib))
    ooz.ooz_decompress.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t]

    def unpack(comp, size, raw):
        if comp == 0xFF or size == len(raw): return bytes(raw)
        b = ctypes.create_string_buffer(size + 64)
        if ooz.ooz_decompress(bytes(raw), len(raw), b, size) != size: sys.exit('error: a game file does not unpack')
        return b.raw[:size]

    m = open_pack(romfs)
    if bytes(m[:8]) != b'ONEPACK\0': sys.exit('error: data.trpfs is not what it should be')
    fb, want, got = FB(m), {fnv(GROUND): GROUND, fnv(RAIN): RAIN}, {}
    root = fb.u64(8)
    n, op = fb.vec(fb.table(root + fb.u32(root))[1])
    for i in range(n):
        off = fb.u64(op + 8 * i)
        t = fb.table(off + fb.u32(off))
        nh, hp = fb.vec(t[0])
        for j, h in enumerate(struct.unpack_from('<%dQ' % nh, m, hp)):
            if h not in want or want[h] in got: continue
            _, fp = fb.vec(t[1])
            e = fp + 4 * j
            ft = fb.table(e + fb.u32(e))
            dn, dp = fb.vec(ft[4])
            got[want[h]] = unpack(m[ft[1]] if ft[1] else 0xFF, fb.u64(ft[3]) if ft[3] else 0, m[dp:dp + dn])
        if len(got) == 2: break
    if len(got) != 2: sys.exit('error: not found in the game files: %s' % ', '.join(sorted(set(want.values()) - set(got))))

    def patch(d, at, fmt, old, new, what):  # (another version of the game may have it elsewhere: then nothing is written)
        if abs(struct.unpack_from(fmt, d, at)[0] - old) > 1e-6: sys.exit('error: %s is not where this expects it (other game version?)' % what)
        struct.pack_into(fmt, d, at, new)
    g = bytearray(got[GROUND])
    if len(g) != 996: sys.exit('error: the ground effects are not the ones this knows (other game version?)')
    patch(g, 0x2F0, '<i', 2, -1, 'the weather "rain"')   # in any weather
    patch(g, 0x2F4, '<i', 3, -1, 'the weather "storm"')
    patch(g, 0x2A0, '<i', 50, 6, 'the number of effects')     # (each is a whole shower now, not a splash)
    patch(g, 0x2EC, '<f', 0.02, 0.3, 'the time between two')
    r = bytearray(got[RAIN])
    name, new = b'et001_rain_wide_range\0', b'et001_rain_under'
    if r[144:144 + len(name)] != name: sys.exit('error: the rain effect is not the one this knows (other game version?)')
    r[144:144 + len(name)] = new.ljust(len(name), b'\0')
    for path, d in ((GROUND, g), (UNDER, r)):
        p = os.path.join(out, 'romfs', *path.split('/'))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(d)
        print('wrote', p)


main()
