#!/usr/bin/env python3
"""Inspect TTF/OTF font metrics and validate the launcher font-scale table.

Launcher rule (UI_FS=13, gfx text scale=cfg_scale/130):
    effective_px = 13 * cfg_scale / 130 = cfg_scale / 10
    stbtt scale = effective_px / (hhea.ascent - hhea.descent)

For pixel-grid TrueType fonts (outline coordinates on a G-unit grid), every
grid cell maps to exactly one pixel when:
    effective_px = (ascent - descent) / G
so cfg_scale = 10 * effective_px.  Any integer multiple k of that effective
size is also exact, but the smallest native (k=1) is usually the readable one.
For ordinary vector fonts there is no exact outline grid; require an integer
effective pixel height (default scale divisible by 10) and pick the clearest
size by rendering the Settings machine-info preview with the real pipeline.

Usage:
    tools/font_scale_scan.py FONT.ttf [...]       inspect fonts
    tools/font_scale_scan.py --verify src/system.c test-assets/share/font
"""
import math
import os
import re
import struct
import sys


def u16(d, o):
    return struct.unpack_from(">H", d, o)[0]


def s16(d, o):
    return struct.unpack_from(">h", d, o)[0]


def u32(d, o):
    return struct.unpack_from(">I", d, o)[0]


class Font:
    def __init__(self, path):
        self.path = path
        d = open(path, "rb").read()
        self.data = d
        base = 0
        if d[:4] == b"ttcf":
            # first face in a TrueType collection
            base = u32(d, 12)
        ntab = u16(d, base + 4)
        self.tables = {}
        for i in range(ntab):
            tag, _sum, off, length = struct.unpack_from(">4sIII", d, base + 12 + i * 16)
            self.tables[tag.decode("latin1")] = (off, length)
        ho = self.tables["head"][0]
        upm = u16(d, ho + 18)
        loca_format = s16(d, ho + 50)
        hh = self.tables["hhea"][0]
        asc, desc, gap = struct.unpack_from(">hhh", d, hh + 4)
        mx = self.tables["maxp"][0]
        ng = u16(d, mx + 4)
        self.upm = upm
        self.ascent = asc
        self.descent = desc
        self.linegap = gap
        self.height = asc - desc
        self.num_glyphs = ng
        self.loca_format = loca_format
        self.family = self._name(1)
        self.subfamily = self._name(2)
        self.cmaps = []
        if "cmap" in self.tables:
            co = self.tables["cmap"][0]
            n = u16(d, co + 2)
            for i in range(n):
                pid, eid, so = struct.unpack_from(">HHI", d, co + 4 + i * 8)
                sub = co + so
                fmt = u16(d, sub)
                if fmt in (4, 12):
                    self.cmaps.append((pid, eid, fmt, sub))

    def has_codepoint(self, cp):
        d = self.data
        for _pid, _eid, fmt, sub in self.cmaps:
            if fmt == 12:
                ng = u32(d, sub + 12)
                lo, hi = 0, ng - 1
                while lo <= hi:
                    mid = (lo + hi) // 2
                    a, b, g = struct.unpack_from(">III", d, sub + 16 + mid * 12)
                    if cp < a:
                        hi = mid - 1
                    elif cp > b:
                        lo = mid + 1
                    else:
                        return g != 0
            elif fmt == 4 and cp <= 0xFFFF:
                seg = u16(d, sub + 6) // 2
                end = sub + 14
                start = end + 2 * seg + 2
                delta = start + 2 * seg
                ro = delta + 2 * seg
                for i in range(seg):
                    en = u16(d, end + 2 * i)
                    st = u16(d, start + 2 * i)
                    if st <= cp <= en:
                        r = u16(d, ro + 2 * i)
                        dl = s16(d, delta + 2 * i)
                        if r == 0:
                            return ((cp + dl) & 0xFFFF) != 0
                        addr = ro + 2 * i + r + 2 * (cp - st)
                        return u16(d, addr) != 0
        return False

    def _name(self, nid):
        if "name" not in self.tables:
            return ""
        d = self.data
        no = self.tables["name"][0]
        _fmt, cnt, so = struct.unpack_from(">HHH", d, no)
        for i in range(cnt):
            pid, eid, lid, nameid, ln, off = struct.unpack_from(">HHHHHH", d, no + 6 + i * 12)
            if nameid == nid and pid == 3:
                try:
                    return d[no + so + off:no + so + off + ln].decode("utf-16-be")
                except Exception:
                    pass
        return ""

    def grid_step(self, max_glyphs=600):
        """GCD of glyph outline coordinate/bbox units (TrueType glyf only)."""
        if "glyf" not in self.tables or "loca" not in self.tables:
            return 1
        d = self.data
        lo = self.tables["loca"][0]
        go = self.tables["glyf"][0]
        n = min(self.num_glyphs, max_glyphs) + 1
        if self.loca_format == 0:
            offs = [u16(d, lo + i * 2) * 2 for i in range(n)]
        else:
            offs = [u32(d, lo + i * 4) for i in range(n)]
        g = 0
        for gid in range(n - 1):
            a, b = go + offs[gid], go + offs[gid + 1]
            if b - a < 12:
                continue
            _nc, xmin, ymin, xmax, ymax = struct.unpack_from(">hhhhh", d, a)
            for v in (xmin, ymin, xmax, ymax):
                g = math.gcd(g, abs(v))
                if g == 1:
                    return 1
        return g if g > 1 else 1

    # Representative Nerd Font / Powerlevel10k glyphs:
    # git branch, Powerline separator, check, folder, clock.
    NERD_PROBES = (0xE0A0, 0xE0B0, 0xF00C, 0xF07B, 0xF017)

    def missing_nerd(self):
        return [cp for cp in self.NERD_PROBES if not self.has_codepoint(cp)]


def inspect(path):
    f = Font(path)
    G = f.grid_step()
    scale_exact = None
    if G > 1 and f.height % G == 0:
        p0 = f.height // G
        scale_exact = 10 * p0
    pixel = G > 1 and scale_exact is not None
    print(f"{os.path.basename(path)}: family={f.family!r} style={f.subfamily!r}")
    print(f"  upm={f.upm} hhea.ascent={f.ascent} descent={f.descent} height={f.height} glyphs={f.num_glyphs}")
    print(f"  outline_grid={G} native_px={(f.height // G) if pixel else '-'} exact_scale={scale_exact if pixel else '-'}")
    if pixel:
        print(f"  pixel-grid font: exact cfg_scale = {scale_exact} (k=1), k=2 -> {scale_exact*2} ...")
    else:
        print("  vector font: no integer outline grid; default scale must be multiple of 10 (integer effective px)")
        print("  candidate scales: " + ", ".join(f"{s} ({s/10:g}px)" for s in range(100, 171, 10)))
    return f, G, scale_exact, pixel


def verify(src_c, fontdir):
    text = open(src_c, encoding="utf-8").read()
    pat = re.compile(r'FONT_PROFILE\s*\(\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*(\d+)\s*,\s*(\d+)\s*\)')
    rows = pat.findall(text)
    if not rows:
        print(f"ERROR: no FONT_PROFILE entries found in {src_c}")
        return 1
    seen_ids = {}
    ok = True
    def_text = text
    hdr = os.path.join(os.path.dirname(src_c), "system.h")
    if os.path.isfile(hdr):
        def_text += open(hdr, encoding="utf-8").read()
    mdef = re.search(r'#define\s+CFG_FONT_DEFAULT\s+(\d+)', def_text)
    mscale = re.search(r'int\s+cfg_scale\s*=\s*(\d+)\s*;', text)
    if not mdef or int(mdef.group(1)) >= len(rows):
        print("  ERROR: CFG_FONT_DEFAULT missing or out of range")
        ok = False
    elif mscale and int(mscale.group(1)) != int(rows[int(mdef.group(1))][3]):
        print(f"  ERROR: cfg_scale={mscale.group(1)} does not match default profile scale={rows[int(mdef.group(1))][3]}")
        ok = False
    for file, zh, en, scale, pid in rows:
        scale = int(scale)
        pid = int(pid)
        path = os.path.join(fontdir, file)
        print(f"[{file}] {zh}/{en} scale={scale}% id={pid}")
        if pid in seen_ids:
            print(f"  ERROR: duplicate persistent id {pid} (also {seen_ids[pid]})")
            ok = False
        seen_ids[pid] = file
        if not (100 <= scale <= 300 and scale % 5 == 0):
            print("  ERROR: default_scale must be 100..300 and a multiple of 5")
            ok = False
        if not os.path.isfile(path):
            print(f"  ERROR: font file missing: {path}")
            ok = False
            continue
        f, G, exact, pixel = inspect(path)
        is_nerd = any(k in (file + " " + zh + " " + en).lower() for k in ("nerd", "meslo", "powerlevel"))
        if pixel:
            if scale % exact != 0 or scale < exact:
                print(f"  ERROR: pixel-grid font needs default_scale = k × {exact} (e.g. {exact}, {exact*2}); got {scale}")
                ok = False
            else:
                print(f"  OK pixel-grid exact ({scale // exact}x grid)")
        else:
            if scale % 10 != 0:
                print(f"  ERROR: vector font default_scale should be a multiple of 10 for integer effective px; got {scale}")
                ok = False
            else:
                print("  OK vector: integer effective px (manual clarity test required)")
        if is_nerd:
            miss = f.missing_nerd()
            if miss:
                print("  ERROR: Nerd icon font missing p10k glyphs: " + ", ".join(f"U+{cp:04X}" for cp in miss))
                ok = False
            else:
                print("  OK Nerd icons: E0A0/E0B0/F00C/F07B/F017 present")
    print("FONT TABLE CHECK:", "OK" if ok else "FAILED")
    return 0 if ok else 1


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    if args[0] == "--verify":
        if len(args) != 3:
            print("usage: font_scale_scan.py --verify src/system.c <fontdir>")
            return 2
        return verify(args[1], args[2])
    rc = 0
    for p in args:
        inspect(p)
    return rc


if __name__ == "__main__":
    sys.exit(main())
