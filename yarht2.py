#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
YaRHT2 - GBA ROM to Pokemon Essentials (Python port of the command line mode)

Usage:
    yarht2.py --analyze <rom>
    yarht2.py <rom> <output dir> [options]
    yarht2.py -i <rom> -o <output dir> [options]
    yarht2.py --export <rom> <output dir> [--maps] [--pokemon] [--trainers] [--audio]
              [--data] [--replace-pbs] [--combined-layers] [--no-scale] [--rom-names]
              [--map-preview]
    (without --maps/--pokemon/--trainers/--audio/--data everything is exported)

Requires Pillow (pip install pillow) for the PNG files.
"""

import math
import os
import re
import struct
import sys
import unicodedata
from array import array

from PIL import Image as PILImage

# =====================================================================
# helpers (Qt semantics)
# =====================================================================


def _qt_is_space(ch):
    o = ord(ch)
    if o == 32 or 9 <= o <= 13:
        return True
    if o > 127:
        return o == 0x85 or o == 0xA0 or unicodedata.category(ch) in ('Zs', 'Zl', 'Zp')
    return False


def qt_trimmed(s):
    b = 0
    e = len(s)
    while b < e and _qt_is_space(s[b]):
        b += 1
    while e > b and _qt_is_space(s[e - 1]):
        e -= 1
    return s[b:e]


def qt_simplified(s):
    parts = []
    cur = []
    for ch in s:
        if _qt_is_space(ch):
            if cur:
                parts.append(''.join(cur))
                cur = []
        else:
            cur.append(ch)
    if cur:
        parts.append(''.join(cur))
    return ' '.join(parts)


def cdiv(a, b):
    """C++ integer division (truncation towards zero)"""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def hexs(v):
    """QString::number(v, 16)"""
    return format(v, 'x')


def clamp(lo, v, hi):
    """qBound"""
    return max(lo, min(v, hi))


def to_int32(v):
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


def to_int8(v):
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def qround(d):
    return int(d + 0.5) if d >= 0.0 else int(d - 0.5)


def qdebug(*parts):
    sys.stderr.write(' '.join(parts) + '\n')
    sys.stderr.flush()


def mkpath(path):
    try:
        os.makedirs(path, exist_ok=True)
    except OSError:
        pass


def write_file(path, data):
    try:
        with open(path, 'wb') as f:
            f.write(data)
        return True
    except OSError:
        return False


def write_text(path, text):
    return write_file(path, text.encode('utf-8'))


# =====================================================================
# images (indexed, every GBA image has at most 256 colors)
# =====================================================================

class Image:
    """Image with one byte per pixel (palette index), index 0 is transparent"""
    __slots__ = ('w', 'h', 'pix', 'pal')

    def __init__(self, w, h, pal, pix=None):
        self.w = w
        self.h = h
        self.pal = pal  # list of (r, g, b, a), pal[0] = (0, 0, 0, 0)
        self.pix = bytearray(w * h) if pix is None else pix

    def copy(self, x, y, w, h):
        out = Image(w, h, self.pal)
        for r in range(h):
            sy = y + r
            if sy < 0 or sy >= self.h:
                continue
            x0 = max(0, x)
            x1 = min(self.w, x + w)
            if x1 <= x0:
                continue
            out.pix[r * w + (x0 - x): r * w + (x1 - x)] = self.pix[sy * self.w + x0: sy * self.w + x1]
        return out

    def mirrored_h(self):
        out = Image(self.w, self.h, self.pal)
        w = self.w
        for r in range(self.h):
            out.pix[r * w:(r + 1) * w] = self.pix[r * w:(r + 1) * w][::-1]
        return out

    def scaled2(self):
        """nearest neighbour scaling to the double size"""
        w = self.w
        out = Image(2 * w, 2 * self.h, self.pal)
        row2 = bytearray(2 * w)
        dst = out.pix
        for r in range(self.h):
            row = self.pix[r * w:(r + 1) * w]
            row2[0::2] = row
            row2[1::2] = row
            o = 4 * w * r
            dst[o:o + 2 * w] = row2
            dst[o + 2 * w:o + 4 * w] = row2
        return out

    def draw(self, src, x, y):
        """QPainter::drawImage (source over, the alpha values are 0 or 255)"""
        for r in range(src.h):
            dy = y + r
            if dy < 0 or dy >= self.h:
                continue
            row = src.pix[r * src.w:(r + 1) * src.w]
            if not any(row):
                continue
            o = dy * self.w + x
            if 0 not in row and x >= 0 and x + src.w <= self.w:
                self.pix[o:o + src.w] = row
            else:
                for i, c in enumerate(row):
                    if c and 0 <= x + i < self.w:
                        self.pix[o + i] = c

    def save(self, path):
        """saved as 8 bit RGBA PNG (like QImage::save of an ARGB32 image)"""
        try:
            pal = list(self.pal) + [(0, 0, 0, 0)] * (256 - len(self.pal))
            im = PILImage.frombytes('P', (self.w, self.h), bytes(self.pix))
            im.putpalette(bytes(v for c in pal for v in c), rawmode='RGBA')
            im.convert('RGBA').save(path)
            return True
        except OSError:
            return False


# =====================================================================
# GBARom
# =====================================================================

def _make_char_table():
    t = [''] * 256
    low = {0x00: " ", 0x01: "À", 0x02: "Á", 0x03: "Â", 0x04: "Ç", 0x05: "È", 0x06: "É",
           0x07: "Ê", 0x08: "Ë", 0x09: "Ì", 0x0B: "Î", 0x0C: "Ï", 0x0D: "Ò", 0x0E: "Ó",
           0x0F: "Ô", 0x10: "Œ", 0x11: "Ù", 0x12: "Ú", 0x13: "Û", 0x14: "Ñ", 0x15: "ß",
           0x16: "à", 0x17: "á", 0x19: "ç", 0x1A: "è", 0x1B: "é", 0x1C: "ê", 0x1D: "ë",
           0x1E: "ì", 0x20: "î", 0x21: "ï", 0x22: "ò", 0x23: "ó", 0x24: "ô", 0x25: "œ",
           0x26: "ù", 0x27: "ú", 0x28: "û", 0x29: "ñ", 0x2A: "º", 0x2B: "ª", 0x2C: "er",
           0x2D: "&", 0x2E: "+"}
    for k, v in low.items():
        t[k] = v
    t[0x34] = "Lv"; t[0x35] = "="; t[0x36] = ";"
    t[0x51] = "¿"; t[0x52] = "¡"
    t[0x53] = "Pk"; t[0x54] = "Mn"; t[0x55] = "Po"; t[0x56] = "Ké"
    t[0x57] = "bl"; t[0x58] = "oc"; t[0x59] = "k"
    t[0x5A] = "Í"; t[0x5B] = "%"; t[0x5C] = "("; t[0x5D] = ")"
    t[0x68] = "â"; t[0x6F] = "í"
    t[0x79] = "↑"; t[0x7A] = "↓"; t[0x7B] = "←"; t[0x7C] = "→"
    t[0x84] = "e"; t[0x85] = "<"; t[0x86] = ">"
    t[0xA0] = "re"
    for i in range(10):
        t[0xA1 + i] = chr(ord('0') + i)
    t[0xAB] = "!"; t[0xAC] = "?"; t[0xAD] = "."; t[0xAE] = "-"
    t[0xAF] = "·"; t[0xB0] = "…"; t[0xB1] = "“"; t[0xB2] = "”"
    t[0xB3] = "'"; t[0xB4] = "'"
    t[0xB5] = "♂"; t[0xB6] = "♀"; t[0xB7] = "¥"; t[0xB8] = ","
    t[0xB9] = "×"; t[0xBA] = "/"
    for i in range(26):
        t[0xBB + i] = chr(ord('A') + i)
    for i in range(26):
        t[0xD5 + i] = chr(ord('a') + i)
    t[0xEF] = "▶"; t[0xF0] = ":"
    t[0xF1] = "Ä"; t[0xF2] = "Ö"; t[0xF3] = "Ü"
    t[0xF4] = "ä"; t[0xF5] = "ö"; t[0xF6] = "ü"
    t[0xFA] = "\n"; t[0xFB] = "\n"; t[0xFE] = "\n"
    return t


CHAR_TABLE = _make_char_table()


def is_printable_char(c):
    if c == 0x00:
        return True
    if c >= 0xFA and c != 0xFF:
        return False
    return CHAR_TABLE[c & 0xFF] != '' and c != 0xFE


PRINTABLE = [is_printable_char(c) for c in range(256)]


def ext_ctrl_code_args(code):
    if code == 0x04:
        return 3
    if code in (0x0B, 0x10):
        return 2
    if code in (0x07, 0x09, 0x0A, 0x0F, 0x15, 0x16, 0x17, 0x18):
        return 0
    return 1


_PLACEHOLDERS = {0x01: "\\PN", 0x02: "[STR_VAR_1]", 0x03: "[STR_VAR_2]", 0x04: "[STR_VAR_3]",
                 0x05: "", 0x06: "[RIVAL]", 0x07: "[VERSION]", 0x08: "[MAGMA]", 0x09: "[AQUA]",
                 0x0A: "[MAXIE]", 0x0B: "[ARCHIE]", 0x0C: "[GROUDON]", 0x0D: "[KYOGRE]"}


def placeholder(i):
    if i in _PLACEHOLDERS:
        return _PLACEHOLDERS[i]
    return "[PLACEHOLDER_%d]" % i


class GBARom:
    """Raw access to a GBA ROM image. All offsets are file offsets."""

    def __init__(self, path):
        self.path = path
        self.d = b''
        self.valid = False
        self.cache = {}
        self._lz_cache = {}
        try:
            if os.path.isfile(path):
                with open(path, 'rb') as f:
                    self.d = f.read()
                self.valid = len(self.d) >= 0x200
        except OSError:
            pass
        self.n = len(self.d)

    def size(self):
        return self.n

    def is_rom_pointer(self, value):
        value &= 0xFFFFFFFF
        if value < 0x08000000 or value >= 0x0A000000:
            return False
        return value - 0x08000000 < self.n

    def read_offset(self, pos):
        if pos < 0:
            return pos
        if self.n < pos + 4:
            return -1
        d = self.d
        v = d[pos] | (d[pos + 1] << 8) | (d[pos + 2] << 16) | (d[pos + 3] << 24)
        if v < 0x08000000 or v >= 0x0A000000 or v - 0x08000000 >= self.n:
            return -1
        return v - 0x08000000

    def is_null(self, pos):
        if pos < 0 or pos + 3 >= self.n:
            return False
        d = self.d
        return d[pos] == 0 and d[pos + 1] == 0 and d[pos + 2] == 0 and d[pos + 3] == 0

    def read8(self, pos):
        if pos < 0 or pos >= self.n:
            return 0
        return self.d[pos]

    def read16(self, pos):
        if pos < 0 or pos + 1 >= self.n:
            return 0
        d = self.d
        return d[pos] | (d[pos + 1] << 8)

    def read16_signed(self, pos):
        v = self.read16(pos)
        return v - 0x10000 if v & 0x8000 else v

    def read24(self, pos):
        if pos < 0 or pos + 2 >= self.n:
            return 0
        d = self.d
        return d[pos] | (d[pos + 1] << 8) | (d[pos + 2] << 16)

    def read32(self, pos):
        """signed like the C++ version (int)"""
        if pos < 0 or pos + 3 >= self.n:
            return 0
        d = self.d
        v = d[pos] | (d[pos + 1] << 8) | (d[pos + 2] << 16) | (d[pos + 3] << 24)
        return v - 0x100000000 if v & 0x80000000 else v

    def read_text(self, pos, length):
        result = []
        i = 0
        while i < length:
            c = self.read8(pos)
            pos += 1
            if c == 0xFF:
                result.append("\n-----------\n")
            elif c == 0xFC:
                code = self.read8(pos)
                pos += 1
                i += 1
                args = ext_ctrl_code_args(code)
                pos += args
                i += args
            elif c == 0xFD:
                result.append(placeholder(self.read8(pos)))
                pos += 1
                i += 1
            elif c in (0xF7, 0xF8, 0xF9):
                pos += 1
                i += 1
            else:
                result.append(CHAR_TABLE[c])
            i += 1
        return ''.join(result)

    def read_text_until_ff(self, pos):
        i = 0
        while pos + i < self.n and self.read8(pos + i) != 0xFF and i < 0x10000:
            i += 1
        return self.read_text(pos, i), i

    def read_fixed_text(self, pos, field_len):
        i = 0
        while i < field_len and self.read8(pos + i) != 0xFF:
            i += 1
        return self.read_text(pos, i)

    def read_message(self, pos, max_len=1024):
        paragraphs = []
        lines = []
        line = []
        if pos < 0:
            return paragraphs
        i = 0
        while i < max_len:
            if pos >= self.n:
                break
            c = self.read8(pos)
            pos += 1
            if c == 0xFF:
                break
            elif c == 0xFE:
                lines.append(''.join(line))
                line = []
            elif c in (0xFA, 0xFB):
                lines.append(''.join(line))
                paragraphs.append(lines)
                lines = []
                line = []
            elif c == 0xFC:
                code = self.read8(pos)
                pos += 1
                i += 1
                args = ext_ctrl_code_args(code)
                pos += args
                i += args
            elif c == 0xFD:
                line.append(placeholder(self.read8(pos)))
                pos += 1
                i += 1
            elif c in (0xF7, 0xF8, 0xF9):
                pos += 1
                i += 1
            else:
                line.append(CHAR_TABLE[c])
            i += 1
        line = ''.join(line)
        if line != '' or lines:
            lines.append(line)
            paragraphs.append(lines)
        return paragraphs

    def is_text(self, pos, min_len, max_len, allow_control=False):
        if pos < 0 or pos >= self.n:
            return False
        d = self.d
        n = self.n
        i = 0
        while i <= max_len:
            p = pos + i
            c = d[p] if p < n else 0
            if c == 0xFF:
                return i >= min_len
            if allow_control:
                if c == 0xFE or c == 0xFA or c == 0xFB:
                    i += 1
                    continue
                if c == 0xFC or c == 0xFD:
                    i += 2
                    continue
            if not PRINTABLE[c]:
                return False
            i += 1
        return False

    def lz77_size(self, offset):
        if self.read8(offset) != 0x10:
            return -1
        return self.read24(offset + 1)

    def is_lz77(self, offset, expected_size=-1):
        if offset < 0 or offset + 4 >= self.n:
            return False
        size = self.lz77_size(offset)
        if size <= 0 or size > 0x40000:
            return False
        if expected_size >= 0 and size != expected_size:
            return False
        return (self.d[offset + 4] & 0x80) == 0

    def decompress(self, offset):
        cached = self._lz_cache.get(offset)
        if cached is not None:
            return cached
        r = self._decompress(offset)
        self._lz_cache[offset] = r
        return r

    def _decompress(self, offset):
        d = self.d
        n = self.n
        if offset < 0 or offset + 4 >= n:
            return b''
        length = self.read24(offset + 1)
        if length <= 0 or length > 0x100000:
            return b''
        result = bytearray(length)
        dest = 0
        offset += 4
        while True:
            if offset >= n:
                return b''
            flags = d[offset]
            offset += 1
            for _ in range(8):
                if flags & 0x80:
                    v1 = d[offset] if offset < n else 0
                    v2 = d[offset + 1] if offset + 1 < n else 0
                    offset += 2
                    size = (v1 >> 4) + 3
                    dist = ((v1 & 0xF) << 8 | v2) + 1
                    pos = dest - dist
                    if dest + size > length:
                        size = length - dest
                    if pos < 0:
                        qdebug("compression error")
                        return b''
                    if dist >= size:
                        result[dest:dest + size] = result[pos:pos + size]
                        dest += size
                    else:
                        for j in range(size):
                            result[dest] = result[pos + j]
                            dest += 1
                else:
                    result[dest] = d[offset] if offset < n else 0
                    offset += 1
                    dest += 1
                flags <<= 1
                if dest == length:
                    return bytes(result)

    def read_bytes(self, offset, size):
        if offset < 0:
            return b''
        return self.d[offset:offset + size]

    def game_code(self):
        return self.d[0xAC:0xB0].decode('latin-1')

    def game_title(self):
        return qt_trimmed(self.d[0xA0:0xAC].decode('latin-1'))

    # ---- fast scanning helpers (cached) ----

    def pointer_list(self):
        """(pos, target) of all 4 byte aligned ROM pointers"""
        pl = self.cache.get('pointers')
        if pl is None:
            n = self.n
            n4 = n & ~3
            words = array('I')
            words.frombytes(self.d[:n4])
            if sys.byteorder != 'little':
                words.byteswap()
            lo = 0x08000000
            hi = min(0x0A000000, 0x08000000 + n)
            pl = [(4 * i, v - lo) for i, v in enumerate(words) if lo <= v < hi]
            self.cache['pointers'] = pl
        return pl

    def char_classes(self):
        """one byte per ROM byte: '0' 0x00, 'F' 0xFF, 'a' printable, 'x' other"""
        cls = self.cache.get('classes')
        if cls is None:
            table = bytearray(256)
            for c in range(256):
                if c == 0:
                    table[c] = ord('0')
                elif c == 0xFF:
                    table[c] = ord('F')
                elif PRINTABLE[c]:
                    table[c] = ord('a')
                else:
                    table[c] = ord('x')
            cls = self.d.translate(bytes(table))
            self.cache['classes'] = cls
        return cls

    def fixed_name_positions(self, field_len):
        """all positions p with is_fixed_name(p, field_len), ascending"""
        key = ('fixed', field_len)
        r = self.cache.get(key)
        if r is None:
            pattern = re.compile(b'(?=[ax][0a]{0,%d}F)' % (field_len - 2))
            r = [m.start() for m in pattern.finditer(self.char_classes())]
            self.cache[key] = r
        return r


# =====================================================================
# engine
# =====================================================================

ENGINE_UNKNOWN = 0
ENGINE_FRLG = 1
ENGINE_RSE = 2


class EngineInfo:
    def __init__(self, engine=ENGINE_UNKNOWN, emerald=False):
        self.engine = engine
        self.emerald = emerald
        self.game_code = ''
        self.game_title = ''
        self.primary_tiles = 640
        self.total_tiles = 1024
        self.primary_metatiles = 640
        self.total_metatiles = 1024
        self.primary_palettes = 7
        self.total_palettes = 13
        self.attributes_field = 0x14
        self.attribute_size = 4
        if engine == ENGINE_RSE:
            self.primary_tiles = 512
            self.total_tiles = 1024
            self.primary_metatiles = 512
            self.total_metatiles = 1024
            self.primary_palettes = 6
            self.total_palettes = 13
            self.attributes_field = 0x10
            self.attribute_size = 2

    def name(self):
        if self.engine == ENGINE_FRLG:
            return "FireRed/LeafGreen"
        if self.engine == ENGINE_RSE:
            return "Emerald" if self.emerald else "Ruby/Sapphire"
        return "Unknown"

    def behavior(self, attr):
        return (attr & 0xFF) if self.engine == ENGINE_RSE else (attr & 0x1FF)

    def layer_type(self, attr):
        return ((attr >> 12) & 0xF) if self.engine == ENGINE_RSE else ((attr >> 29) & 0x3)


# =====================================================================
# OffsetFinder
# =====================================================================

def _for_each_match(rom, pattern, step, func):
    """calls func(pos) for every match of the pattern (None = wildcard), stops if func returns False"""
    d = rom.d
    plen = len(pattern)
    limit = rom.n - plen
    first = bytes([pattern[0]])
    fixed = [(i, b) for i, b in enumerate(pattern) if b is not None]
    i = d.find(first, 0)
    while 0 <= i < limit:
        if i % step == 0 and all(d[i + k] == b for k, b in fixed):
            if not func(i):
                return
        i = d.find(first, i + 1)


def is_fixed_name(rom, pos, field_len):
    c = rom.read8(pos)
    if c == 0xFF or c == 0x00:
        return False
    for i in range(1, field_len):
        c = rom.read8(pos + i)
        if c == 0xFF:
            return True
        if not PRINTABLE[c]:
            return False
    return False


def _cached(rom, key, func):
    if key in rom.cache:
        return rom.cache[key]
    v = func()
    rom.cache[key] = v
    return v


class OffsetFinder:

    # ---- structure validation ----

    def validate_tileset(self, rom, offset):
        if offset < 0 or offset + 0x18 > rom.n:
            return False
        if rom.read8(offset) > 1 or rom.read8(offset + 1) > 1:
            return False
        if rom.read_offset(offset + 4) < 0:
            return False
        if rom.read_offset(offset + 8) < 0:
            return False
        if rom.read_offset(offset + 12) < 0:
            return False
        for f in (0x10, 0x14):
            if not rom.is_null(offset + f) and not rom.is_rom_pointer(rom.read32(offset + f)):
                return False
        return True

    def validate_layout(self, rom, offset):
        if offset < 0 or offset + 0x18 > rom.n:
            return False
        width = rom.read32(offset)
        height = rom.read32(offset + 4)
        if width <= 0 or height <= 0 or width > 0x400 or height > 0x400:
            return False
        if rom.read_offset(offset + 8) < 0:
            return False
        if rom.read_offset(offset + 12) < 0:
            return False
        if not self.validate_tileset(rom, rom.read_offset(offset + 16)):
            return False
        tileset2 = rom.read_offset(offset + 20)
        if not rom.is_null(offset + 20) and not self.validate_tileset(rom, tileset2):
            return False
        return True

    def validate_map_header(self, rom, offset):
        if offset < 0 or offset + 0x1C > rom.n:
            return False
        cache = rom.cache.setdefault('valid_header', {})
        v = cache.get(offset)
        if v is not None:
            return v
        v = self._validate_map_header(rom, offset)
        cache[offset] = v
        return v

    def _validate_map_header(self, rom, offset):
        if not self.validate_layout(rom, rom.read_offset(offset)):
            return False
        if rom.read_offset(offset + 4) < 0 and not rom.is_null(offset + 4):
            return False
        if rom.read_offset(offset + 8) < 0 and not rom.is_null(offset + 8):
            return False
        if rom.read_offset(offset + 12) < 0 and not rom.is_null(offset + 12):
            return False
        return True

    def count_map_groups(self, rom, offset, want_maps=False):
        groups = 0
        maps = 0
        if offset < 0:
            return (0, 0) if want_maps else 0
        while groups < 256:
            group = rom.read_offset(offset + 4 * groups)
            if group < 0 or not self.validate_map_header(rom, rom.read_offset(group)):
                break
            next_group = rom.read_offset(offset + 4 * (groups + 1))
            m = 0
            while (m < 256 and group + 4 * m != offset and group + 4 * m != next_group
                   and self.validate_map_header(rom, rom.read_offset(group + 4 * m))):
                m += 1
            maps += m
            groups += 1
        return (groups, maps) if want_maps else groups

    # ---- map headers ----

    def find_map_header_offset(self, rom):
        best = [-1, 0]

        def f(i):
            offset = rom.read_offset(i + 4)
            if offset < 0:
                return True
            groups, maps = self.count_map_groups(rom, offset, True)
            if groups > 0 and maps > best[1]:
                best[0] = offset
                best[1] = maps
            return True
        _for_each_match(rom, [0x08, 0x68, 0x70, 0x47], 2, f)
        if best[0] >= 0:
            return best[0]
        return self.find_map_header_offset_structural(rom)

    def find_map_header_offset_structural(self, rom):
        is_header = lambda off: off >= 0 and self.validate_map_header(rom, off)
        best = -1
        best_maps = 0
        checked = set()
        limit = rom.n - 4
        for pos, target in rom.pointer_list():
            if pos >= limit:
                break
            if not is_header(rom.read_offset(target)):
                continue
            nxt = rom.read_offset(pos + 4)
            if nxt < 0 or not is_header(rom.read_offset(nxt)):
                continue
            prev = rom.read_offset(pos - 4)
            if prev >= 0 and is_header(rom.read_offset(prev)):
                continue
            if pos in checked:
                continue
            checked.add(pos)
            groups, maps = self.count_map_groups(rom, pos, True)
            if groups >= 2 and maps > best_maps:
                best = pos
                best_maps = maps
        return best

    # ---- engine detection ----

    def detect_engine(self, rom, map_groups_offset):
        votes_fr = 0
        votes_rse = 0

        def is_code_or_null(pos):
            v = rom.read32(pos) & 0xFFFFFFFF
            return v == 0 or (rom.is_rom_pointer(v) and (v & 1) != 0)

        def is_data(pos):
            v = rom.read32(pos) & 0xFFFFFFFF
            return rom.is_rom_pointer(v) and not (v & 1)

        tilesets = set()
        groups = self.count_map_groups(rom, map_groups_offset)
        g = 0
        while g < groups and len(tilesets) < 200:
            group = rom.read_offset(map_groups_offset + 4 * g)
            for m in range(256):
                header = rom.read_offset(group + 4 * m)
                if not self.validate_map_header(rom, header):
                    break
                layout = rom.read_offset(header)
                tilesets.add(rom.read_offset(layout + 16))
                tilesets.add(rom.read_offset(layout + 20))
            g += 1
        for t in tilesets:
            if t < 0:
                continue
            fr = is_code_or_null(t + 0x10) and is_data(t + 0x14)
            rse = is_data(t + 0x10) and is_code_or_null(t + 0x14)
            if fr and not rse:
                votes_fr += 1
            if rse and not fr:
                votes_rse += 1

        code = rom.game_code()
        engine = ENGINE_UNKNOWN
        if votes_fr > votes_rse:
            engine = ENGINE_FRLG
        elif votes_rse > votes_fr:
            engine = ENGINE_RSE
        elif code.startswith("BPR") or code.startswith("BPG"):
            engine = ENGINE_FRLG
        elif code.startswith("AXV") or code.startswith("AXP") or code.startswith("BPE"):
            engine = ENGINE_RSE
        emerald = not (code.startswith("AXV") or code.startswith("AXP"))
        info = EngineInfo(engine, emerald)
        info.game_code = code
        info.game_title = rom.game_title()
        return info

    # ---- map names ----

    def _first_match_pointer(self, rom, pattern, step, ptr_pos, check_byte=None):
        result = [-1]

        def f(i):
            offset = rom.read_offset(i + ptr_pos)
            if offset >= 0:
                result[0] = offset
                return False
            return True
        _for_each_match(rom, pattern, step, f)
        return result[0]

    def find_map_name_offset_FR_LG(self, rom):
        result = [-1]

        def f(i):
            if rom.read8(i + 11) in (0x08, 0x09):
                result[0] = i + 8
                return False
            return True
        _for_each_match(rom, [0x44, 0x40, 0x46, 0x42], 1, f)
        return result[0]

    def find_map_name_offset_EM(self, rom):
        return self._first_match_pointer(rom, [0x01, 0x1C, 0x0A, 0xE0, None, None, None, None, 0x00, 0x2C, 0x00, 0xD1], 1, 4)

    def find_map_name_offset_RU_SA(self, rom):
        return self._first_match_pointer(rom, [0x69, 0xFD, 0x08, 0xE0, None, None, None, None, 0x00, 0x2A, 0x00, 0xD1], 1, 4)

    def count_name_pointers(self, rom, offset, maximum=1000):
        n = 0
        while n < maximum:
            text = rom.read_offset(offset + 4 * n)
            if text < 0 or not rom.is_text(text, 1, 30, True):
                break
            n += 1
        return n

    def count_region_map_locations(self, rom, offset, maximum=1000):
        n = 0
        while n < maximum:
            e = offset + 8 * n
            x, y, w, h = rom.read8(e), rom.read8(e + 1), rom.read8(e + 2), rom.read8(e + 3)
            if x > 40 or y > 40 or w == 0 or h == 0 or w > 40 or h > 40:
                break
            text = rom.read_offset(e + 4)
            if text < 0 or not rom.is_text(text, 0, 30, True):
                break
            n += 1
        return n

    def find_map_name_offset(self, rom, map_groups_offset):
        """returns (offset, fr_format)"""
        min_sec, max_sec = 255, 0
        groups = self.count_map_groups(rom, map_groups_offset)
        for g in range(groups):
            group = rom.read_offset(map_groups_offset + 4 * g)
            for m in range(256):
                header = rom.read_offset(group + 4 * m)
                if not self.validate_map_header(rom, header):
                    break
                sec = rom.read8(header + 0x14)
                min_sec = min(min_sec, sec)
                max_sec = max(max_sec, sec)
        if min_sec > max_sec:
            min_sec = 0
            max_sec = 0

        engine = self.detect_engine(rom, map_groups_offset)
        fr = engine.engine != ENGINE_RSE
        needed_fr = max(1, (max_sec - min_sec + 1) * 3 // 4)
        needed_rse = max(1, (max_sec + 1) * 3 // 4)

        if fr:
            candidates = [self.find_map_name_offset_FR_LG(rom), self.find_map_name_offset_EM(rom), self.find_map_name_offset_RU_SA(rom)]
        else:
            candidates = [self.find_map_name_offset_EM(rom), self.find_map_name_offset_RU_SA(rom), self.find_map_name_offset_FR_LG(rom)]
        for c in candidates:
            if c < 0:
                continue
            if self.count_name_pointers(rom, c) >= needed_fr and self.count_name_pointers(rom, c) > 1:
                return c, True
            if self.count_region_map_locations(rom, c) >= needed_rse:
                return c, False
            if self.count_region_map_locations(rom, c - 4) >= needed_rse:
                return c - 4, False

        best = -1
        best_diff = 1 << 30
        best_fr = fr
        limit = rom.n - 4
        for pos, _ in rom.pointer_list():
            if pos >= limit:
                break
            if fr:
                if self.count_name_pointers(rom, pos - 4, 1) == 1:
                    continue
                n = self.count_name_pointers(rom, pos, max_sec - min_sec + 200)
                if n >= needed_fr:
                    diff = abs(n - (max_sec - min_sec + 1))
                    if diff < best_diff:
                        best, best_diff, best_fr = pos, diff, True
            else:
                start = pos - 4
                if self.count_region_map_locations(rom, start - 8, 1) == 1:
                    continue
                n = self.count_region_map_locations(rom, start, max_sec + 200)
                if n >= needed_rse:
                    diff = abs(n - (max_sec + 1))
                    if diff < best_diff:
                        best, best_diff, best_fr = start, diff, False
        return best, best_fr

    # ---- overworld sprites ----

    def validate_event_graphics_info(self, rom, offset):
        if offset < 0 or offset + 0x24 > rom.n:
            return False
        width = rom.read16(offset + 8)
        height = rom.read16(offset + 10)
        if width <= 0 or height <= 0 or width > 128 or height > 128:
            return False
        if width % 8 != 0 or height % 8 != 0:
            return False
        if rom.read_offset(offset + 0x10) < 0:
            return False
        images = rom.read_offset(offset + 0x1C)
        if images < 0:
            return False
        if rom.read_offset(images) < 0:
            return False
        size = rom.read16(images + 4)
        if size <= 0 or size > width * height // 2 or size % 32 != 0:
            return False
        return True

    def count_event_graphics(self, rom, table_offset):
        n = 0
        if table_offset < 0:
            return 0
        while n < 4096 and self.validate_event_graphics_info(rom, rom.read_offset(table_offset + 4 * n)):
            n += 1
        return n

    def find_event_pic_offset(self, rom):
        cache = {}
        valid = set()
        limit = rom.n - 4
        for pos, target in rom.pointer_list():
            if pos >= limit:
                break
            v = cache.get(target)
            if v is None:
                v = self.validate_event_graphics_info(rom, target)
                cache[target] = v
            if v:
                valid.add(pos // 4)
        best = -1
        best_len = 0
        for i in sorted(valid):
            if i - 1 in valid:
                continue
            j = i
            while j + 1 in valid:
                j += 1
            run = j - i + 1
            if run > best_len:
                best_len = run
                best = 4 * i
        return best if best_len >= 20 else -1

    def count_sprite_palettes(self, rom, offset, tags):
        n = 0
        found = set()
        while n < 1024:
            e = offset + 8 * n
            if rom.read_offset(e) < 0 or rom.read16(e + 6) != 0:
                break
            tag = rom.read16(e + 4)
            if tag in tags:
                found.add(tag)
            n += 1
        return n, len(found)

    def find_event_palettes_offset_pattern(self, rom):
        return self._first_match_pointer(rom, [0x40, 0x18, 0x00, 0xF0, 0x21, 0xF8, 0x01, 0xBC, 0x00, 0x47, 0x00, 0x00], 1, 16)

    def find_event_palettes_offset(self, rom, event_pic_offset):
        tags = set()
        count = self.count_event_graphics(rom, event_pic_offset)
        for i in range(count):
            tags.add(rom.read16(rom.read_offset(event_pic_offset + 4 * i) + 2))
        needed = max(1, len(tags) // 2)

        candidate = self.find_event_palettes_offset_pattern(rom)
        if candidate >= 0:
            _, covered = self.count_sprite_palettes(rom, candidate, tags)
            if covered >= needed or not tags:
                return candidate

        best = -1
        best_cov = 0
        limit = rom.n - 4
        for pos, _ in rom.pointer_list():
            if pos >= limit:
                break
            if rom.read16(pos + 6) != 0 or rom.read16(pos + 4) not in tags:
                continue
            if rom.read_offset(pos - 8) >= 0 and rom.read16(pos - 2) == 0 and rom.read16(pos - 4) in tags:
                continue
            _, cov = self.count_sprite_palettes(rom, pos, tags)
            if cov > best_cov:
                best = pos
                best_cov = cov
        return best if best_cov >= needed else candidate

    # ---- wild encounters ----

    def validate_wild_header(self, rom, offset, allow_empty=False):
        valid_infos = 0
        for i in range(4):
            p = offset + 4 + 4 * i
            if rom.is_null(p):
                continue
            info = rom.read_offset(p)
            if info < 0:
                return False
            mons = rom.read_offset(info + 4)
            if mons < 0:
                return False
            mn, mx, species = rom.read8(mons), rom.read8(mons + 1), rom.read16(mons + 2)
            if mn == 0 or mx < mn or mx > 100 or species > 0x1000:
                return False
            valid_infos += 1
        return valid_infos > 0 or allow_empty

    def count_wild_headers(self, rom, offset):
        n = 0
        if offset < 0:
            return 0
        while n < 4096 and rom.read8(offset + 20 * n) != 0xFF and self.validate_wild_header(rom, offset + 20 * n, True):
            n += 1
        return n

    def find_map_encounter_offset_FR_LG(self, rom):
        return self._first_match_pointer(rom, [0x14, 0xD0, 0x20, 0x1C, 0x13, 0xE0, 0x00, 0x00], 1, 8)

    def find_map_encounter_offset_EM(self, rom):
        return self._first_match_pointer(rom, [0x00, 0x04, 0x04, 0x0C, 0x20, 0x1C, 0x12, 0xE0], 1, 8)

    def find_map_encounter_offset_RU_SA(self, rom):
        return self._first_match_pointer(rom, [0x81, 0x42, 0x05, 0xD1, 0x18, 0x1C, 0x0E, 0xE0], 1, 8)

    def find_map_encounter_offset(self, rom, map_groups_offset=-1):
        candidates = [self.find_map_encounter_offset_FR_LG(rom), self.find_map_encounter_offset_EM(rom),
                      self.find_map_encounter_offset_RU_SA(rom)]
        for c in candidates:
            if c >= 0 and self.count_wild_headers(rom, c) >= 5:
                return c

        best = -1
        best_n = 0
        n_rom = rom.n
        ptrs = set(p for p, _ in rom.pointer_list())
        pos = 0
        while pos + 20 < n_rom:
            ok = True
            nptr = 0
            for i in range(4):
                p = pos + 4 + 4 * i
                if rom.is_null(p):
                    continue
                if p not in ptrs:
                    ok = False
                    break
                nptr += 1
            if not ok or nptr == 0:
                pos += 4
                continue
            if not self.validate_wild_header(rom, pos):
                pos += 4
                continue
            if pos >= 20 and self.validate_wild_header(rom, pos - 20):
                pos += 4
                continue
            n = self.count_wild_headers(rom, pos)
            if n > best_n:
                best = pos
                best_n = n
            pos += 20 * max(0, n - 1)
            pos += 4
        return best if best_n >= 5 else -1

    # ---- pokemon (GameFreak ROM header) ----

    def gf_header_table(self, rom, field):
        return rom.read_offset(0x100 + field)

    def find_longest_tables(self, rom, counter, min_len, count):
        found = []
        limit = rom.n - 4
        for pos, _ in rom.pointer_list():
            if pos >= limit:
                break
            if counter(pos - 8) > 0:
                continue
            n = counter(pos)
            if n >= min_len:
                found.append((n, pos))
        found.sort(key=lambda x: -x[0])
        result = [found[i][1] for i in range(min(count, len(found)))]
        result.sort()
        return result

    def find_pokemon_name_offset(self, rom):
        return _cached(rom, 'pokemon_names', lambda: self._find_pokemon_name_offset(rom))

    def _find_pokemon_name_offset(self, rom):
        offset = self.gf_header_table(rom, 0x44)
        if self.count_fixed_names(rom, offset, 11) >= 100:
            return offset
        run = {}
        for p in reversed(rom.fixed_name_positions(11)):
            if p <= rom.n - 11:
                run[p] = min(60000, 1 + run.get(p + 11, 0))
        best = -1
        best_n = 0
        for p in sorted(run):
            if p < rom.n - 11 and run[p] > best_n:
                best_n = run[p]
                best = p
        return best if best_n >= 100 else offset

    def find_front_sprite_offset(self, rom):
        def f():
            offset = self.gf_header_table(rom, 0x28)
            if self.count_compressed_sheets(rom, offset, 0x800) >= 100:
                return offset
            t = self.find_longest_tables(rom, lambda p: self.count_compressed_sheets(rom, p, 0x800), 200, 2)
            return offset if not t else t[0]
        return _cached(rom, 'front', f)

    def find_back_sprite_offset(self, rom):
        def f():
            offset = self.gf_header_table(rom, 0x2C)
            if self.count_compressed_sheets(rom, offset, 0x800) >= 100:
                return offset
            t = self.find_longest_tables(rom, lambda p: self.count_compressed_sheets(rom, p, 0x800), 200, 2)
            return offset if len(t) < 2 else t[-1]
        return _cached(rom, 'back', f)

    def find_pokemon_palette_offset(self, rom):
        def f():
            offset = self.gf_header_table(rom, 0x30)
            if self.count_compressed_palettes(rom, offset) >= 100:
                return offset
            t = self.find_longest_tables(rom, lambda p: self.count_compressed_palettes(rom, p), 200, 2)
            return offset if not t else t[0]
        return _cached(rom, 'palettes', f)

    def find_pokemon_shiny_palette_offset(self, rom):
        def f():
            offset = self.gf_header_table(rom, 0x34)
            if self.count_compressed_palettes(rom, offset) >= 100:
                return offset
            t = self.find_longest_tables(rom, lambda p: self.count_compressed_palettes(rom, p), 200, 2)
            return offset if len(t) < 2 else t[-1]
        return _cached(rom, 'shiny', f)

    def find_pokemon_icon_offset(self, rom):
        return self.gf_header_table(rom, 0x38)

    def find_pokemon_icon_palette_index_offset(self, rom):
        return self.gf_header_table(rom, 0x3C)

    def find_pokemon_icon_palette_offset(self, rom):
        return self.gf_header_table(rom, 0x40)

    def find_move_name_offset(self, rom):
        return self.gf_header_table(rom, 0x48)

    def count_fixed_names(self, rom, offset, field_len, maximum=2000):
        n = 0
        if offset < 0:
            return 0
        while n < maximum and is_fixed_name(rom, offset + field_len * n, field_len):
            n += 1
        return n

    def count_compressed_sheets(self, rom, offset, sheet_size):
        n = 0
        if offset < 0:
            return 0
        while n < 4096:
            e = offset + 8 * n
            data = rom.read_offset(e)
            if data < 0 or not rom.is_lz77(data):
                break
            if sheet_size > 0:
                size = rom.lz77_size(data)
                field = rom.read16(e + 4)
                if size % sheet_size != 0 or size > 4 * sheet_size:
                    break
                if field == 0 or field % sheet_size != 0 or field > 4 * sheet_size:
                    break
            n += 1
        return n

    def count_compressed_palettes(self, rom, offset):
        n = 0
        if offset < 0:
            return 0
        while n < 4096:
            data = rom.read_offset(offset + 8 * n)
            if data < 0 or not rom.is_lz77(data, 0x20):
                break
            n += 1
        return n

    def count_species(self, rom, name_offset=-1, front_offset=-1):
        if name_offset < 0:
            name_offset = self.find_pokemon_name_offset(rom)
        if front_offset < 0:
            front_offset = self.find_front_sprite_offset(rom)
        start = name_offset
        while rom.read8(start) == 0xFF and start - name_offset < 11:
            start += 1
        names = self.count_fixed_names(rom, start, 11, 4096)
        move_names = self.find_move_name_offset(rom)
        if move_names > start and (move_names - start) % 11 == 0 and (move_names - start) // 11 < names:
            names = (move_names - start) // 11
        else:
            for k in range(100, names):
                if self.count_fixed_names(rom, start + 11 * k, 13, 200) >= 200:
                    names = k
                    break
        pics = self.count_compressed_sheets(rom, front_offset, 0)
        count = names
        if 0 < pics < count:
            count = pics
        if count < 100:
            count = 412
        return count

    def count_items(self, rom, offset):
        n = 0
        if offset < 0:
            return 0
        while n < 2000:
            e = offset + 0x2C * n
            i = rom.read16(e + 14)
            if i != n and i != 0:
                break
            if n > 0 and not is_fixed_name(rom, e, 14):
                break
            if rom.read_offset(e + 0x14) < 0 and not rom.is_null(e + 0x14):
                break
            n += 1
        return n

    def find_item_offset(self, rom):
        offset = self.gf_header_table(rom, 0xC8)
        if self.count_items(rom, offset) >= 100:
            return offset
        best = -1
        best_n = 0
        limit = rom.n - 3 * 0x2C
        p = 0
        while p < limit:
            if rom.read16(p + 14) == 0 and rom.read16(p + 0x2C + 14) == 1 and rom.read16(p + 2 * 0x2C + 14) == 2:
                n = self.count_items(rom, p)
                if n > best_n:
                    best_n = n
                    best = p
            p += 4
        return best if best_n >= 100 else -1

    # ---- trainers ----

    def find_trainer_front_pic_offset(self, rom):
        mon_tables = {self.find_front_sprite_offset(rom), self.find_back_sprite_offset(rom)}
        species = self.count_species(rom)
        excluded = []
        for t in mon_tables:
            if t >= 0:
                excluded.append((t, t + 8 * self.count_compressed_sheets(rom, t, 0x800)))
        best = -1
        best_n = 0
        limit = rom.n - 4
        for pos, target in rom.pointer_list():
            if pos >= limit:
                break
            if (rom.read16(pos + 4) & 0x7FF) != 0:
                continue
            if any(a <= pos < b for a, b in excluded):
                continue
            if not rom.is_lz77(target, 0x800):
                continue
            if self.count_compressed_sheets(rom, pos - 8, 0x800) > 0:
                continue
            n = self.count_compressed_sheets(rom, pos, 0x800)
            if n >= species * 9 // 10:
                continue
            if n > best_n:
                best = pos
                best_n = n
        return best if best_n >= 10 else -1

    def find_trainer_front_pic_palette_offset(self, rom, pic_offset):
        pics = self.count_compressed_sheets(rom, pic_offset, 0x800)
        mon_tables = {self.find_pokemon_palette_offset(rom), self.find_pokemon_shiny_palette_offset(rom)}
        excluded = []
        for t in mon_tables:
            if t >= 0:
                excluded.append((t, t + 8 * self.count_compressed_palettes(rom, t)))
        best = -1
        best_diff = 1 << 30
        limit = rom.n - 4
        for pos, target in rom.pointer_list():
            if pos >= limit:
                break
            if any(a <= pos < b for a, b in excluded):
                continue
            if not rom.is_lz77(target, 0x20):
                continue
            if self.count_compressed_palettes(rom, pos - 8) > 0:
                continue
            n = self.count_compressed_palettes(rom, pos)
            if n < 10:
                continue
            diff = abs(n - pics) * 0x10000 + min(0xFFFF, abs(pos - pic_offset) // 256)
            if diff < best_diff:
                best = pos
                best_diff = diff
        return best

    def find_trainer_class_names(self, rom):
        excluded = {self.find_move_name_offset(rom), self.gf_header_table(rom, 0xC0)}
        length = rom.n
        run = {}
        for p in reversed(rom.fixed_name_positions(13)):
            if p <= length - 13:
                run[p] = min(60000, 1 + run.get(p + 13, 0))
        starts = []
        for p in sorted(run):
            if p >= length - 13:
                continue
            n = run[p]
            if n < 20:
                continue
            if p >= 13 and run.get(p - 13, 0) > 0:
                continue
            aligned = 0
            for i in range(1, n):
                c = rom.read8(p + 13 * i - 1)
                if c == 0x00 or c == 0xFF:
                    aligned += 1
            starts.append((n, p, aligned))
        starts.sort(key=lambda s: (-s[2], -s[0]))
        covered = []
        for e in excluded:
            if e >= 0:
                covered.append((e, e + 13 * self.count_fixed_names(rom, e, 13)))
        best = -1
        for n, p, aligned in starts:
            begin, end = p, p + 13 * n
            overlaps = any(begin < b and a < end for a, b in covered)
            covered.append((begin, end))
            if overlaps:
                continue
            if n <= 256:
                best = begin
                break
        return best


# =====================================================================
# RomAnalysis
# =====================================================================

def essentials_internal_name(name):
    result = []
    for c in name:
        if c == '♀':
            result.append("fE")
        elif c == '♂':
            result.append("mA")
        else:
            dd = unicodedata.normalize('NFD', c)
            base = dd[0] if dd else c
            if base == 'ß':
                result.append("SS")
                continue
            if base.isalnum() and ord(base) < 128:
                result.append(base.upper())
    r = ''.join(result)
    if r and r[0].isdigit():
        r = "X" + r
    return r


def essentials_internal_names(names):
    result = []
    used = set()
    for n in names:
        i = essentials_internal_name(n)
        if not i:
            result.append("")
            continue
        unique = i
        k = 2
        while unique in used:
            unique = i + "_" + str(k)
            k += 1
        used.add(unique)
        result.append(unique)
    return result


class RomAnalysis:
    def __init__(self):
        self.engine = EngineInfo()
        self.map_groups = -1
        self.map_group_count = 0
        self.map_count = 0
        self.map_names = -1
        self.map_names_fr_format = True
        self.event_pics = -1
        self.event_pic_count = 0
        self.event_palettes = -1
        self.encounters = -1
        self.encounter_count = 0
        self.species_names = -1
        self.species_count = 0
        self.front_pics = -1
        self.back_pics = -1
        self.palettes = -1
        self.shiny_palettes = -1
        self.icons = -1
        self.icon_palette_indices = -1
        self.icon_palettes = -1
        self.items = -1
        self.item_count = 0
        self.trainer_pics = -1
        self.trainer_pic_count = 0
        self.trainer_palettes = -1
        self.trainer_class_names = -1
        self.trainer_class_count = 0
        self.song_table = -1
        self.song_count = 0
        self.cry_table = -1
        self.cry_count = 0

    @staticmethod
    def analyze(rom):
        a = RomAnalysis()
        f = OffsetFinder()
        if rom is None or not rom.valid:
            return a
        a.map_groups = f.find_map_header_offset(rom)
        a.map_group_count, a.map_count = f.count_map_groups(rom, a.map_groups, True)
        a.engine = f.detect_engine(rom, a.map_groups)
        a.map_names, a.map_names_fr_format = f.find_map_name_offset(rom, a.map_groups)
        a.event_pics = f.find_event_pic_offset(rom)
        a.event_pic_count = f.count_event_graphics(rom, a.event_pics)
        a.event_palettes = f.find_event_palettes_offset(rom, a.event_pics)
        a.encounters = f.find_map_encounter_offset(rom, a.map_groups)
        a.encounter_count = f.count_wild_headers(rom, a.encounters)

        a.species_names = f.find_pokemon_name_offset(rom)
        a.front_pics = f.find_front_sprite_offset(rom)
        a.back_pics = f.find_back_sprite_offset(rom)
        a.palettes = f.find_pokemon_palette_offset(rom)
        a.shiny_palettes = f.find_pokemon_shiny_palette_offset(rom)
        a.icons = f.find_pokemon_icon_offset(rom)
        a.icon_palette_indices = f.find_pokemon_icon_palette_index_offset(rom)
        a.icon_palettes = f.find_pokemon_icon_palette_offset(rom)
        a.species_count = f.count_species(rom, a.species_names, a.front_pics)

        a.items = f.find_item_offset(rom)
        a.item_count = f.count_items(rom, a.items)

        a.trainer_pics = f.find_trainer_front_pic_offset(rom)
        a.trainer_pic_count = f.count_compressed_sheets(rom, a.trainer_pics, 0x800)
        a.trainer_palettes = f.find_trainer_front_pic_palette_offset(rom, a.trainer_pics)
        a.trainer_class_names = f.find_trainer_class_names(rom)
        a.trainer_class_count = f.count_fixed_names(rom, a.trainer_class_names, 13, 256)

        sound = SoundExporter(rom)
        a.song_table = sound.find_song_table()
        a.song_count = sound.count_songs(a.song_table)
        a.cry_table = sound.find_cry_table()
        a.cry_count = sound.count_cries(a.cry_table)
        return a

    @staticmethod
    def species_internal_names(rom, offset, count):
        names = []
        start = offset
        while rom.read8(start) == 0xFF and start - offset < 11:
            start += 1
        for i in range(count):
            names.append(qt_trimmed(rom.read_fixed_text(start + 11 * i, 11)))
        result = essentials_internal_names(names)
        if result:
            result[0] = ""
        return result

    @staticmethod
    def item_internal_names(rom, offset, count):
        names = [qt_trimmed(rom.read_fixed_text(offset + 0x2C * i, 14)) for i in range(count)]
        result = essentials_internal_names(names)
        if result:
            result[0] = ""
        return result

    def summary(self):
        def h(v):
            return "not found" if v < 0 else "0x%06x" % v
        e = self.engine
        lines = [
            "Engine: %s (game code %s, title %s)" % (e.name(), e.game_code, e.game_title),
            "Map groups: %s (%d groups, %d maps)" % (h(self.map_groups), self.map_group_count, self.map_count),
            "Map names: %s (%s)" % (h(self.map_names), "FRLG pointer table" if self.map_names_fr_format else "RSE region map table"),
            "Overworld sprites: %s (%d), palettes: %s" % (h(self.event_pics), self.event_pic_count, h(self.event_palettes)),
            "Wild encounters: %s (%d headers)" % (h(self.encounters), self.encounter_count),
            "Species: %s names (%d), front %s, back %s" % (h(self.species_names), self.species_count, h(self.front_pics), h(self.back_pics)),
            "Items: %s (%d)" % (h(self.items), self.item_count),
            "Trainer pics: %s (%d), palettes %s, classes %s (%d)" % (h(self.trainer_pics), self.trainer_pic_count,
                                                                    h(self.trainer_palettes), h(self.trainer_class_names), self.trainer_class_count),
            "Songs: %s (%d), cries %s (%d)" % (h(self.song_table), self.song_count, h(self.cry_table), self.cry_count),
        ]
        return "\n".join(lines)


# =====================================================================
# SoundExporter (MP2K / m4a: songs -> MIDI + SoundFont, cries -> WAV)
# =====================================================================

CLOCK_TABLE = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24,
               28, 30, 32, 36, 40, 42, 44, 48, 52, 54, 56, 60, 64, 66, 68, 72, 76, 78, 80, 84, 88, 90, 92, 96]
DELTA_TABLE = [0, 1, 4, 9, 16, 25, 36, 49, -64, -49, -36, -25, -16, -9, -4, -1]
MIDI_DIVISION = 24


def put16(b, v):
    b += bytes((v & 0xFF, (v >> 8) & 0xFF))


def put32(b, v):
    v &= 0xFFFFFFFF
    b += bytes(((v >> (8 * i)) & 0xFF) for i in range(4))


def put32be(b, v):
    v &= 0xFFFFFFFF
    b += bytes(((v >> (8 * i)) & 0xFF) for i in (3, 2, 1, 0))


def put16be(b, v):
    b += bytes(((v >> 8) & 0xFF, v & 0xFF))


def put_name(b, name, length):
    n = name.encode('latin-1', 'replace')[:length - 1]
    b += n
    b += bytes(length - len(n))


def riff_chunk(cid, data):
    b = bytearray(cid)
    put32(b, len(data))
    b += data
    if len(data) & 1:
        b += b'\x00'
    return b


def list_chunk(ctype, data):
    return riff_chunk(b'LIST', bytes(ctype) + bytes(data))


def put_vlq(b, v):
    v &= 0xFFFFFFFF
    tmp = [v & 0x7F]
    v >>= 7
    while v:
        tmp.append((v & 0x7F) | 0x80)
        v >>= 7
    b += bytes(reversed(tmp))


def midi_track(events, end_tick):
    """events: list of (tick, order, data), sorted stable by (tick, order)"""
    events = sorted(events, key=lambda e: (e[0], e[1]))
    data = bytearray()
    last = 0
    for tick, _, ed in events:
        put_vlq(data, tick - last)
        data += ed
        last = tick
    put_vlq(data, max(0, end_tick - last))
    data += b'\xFF\x2F\x00'
    track = bytearray(b'MTrk')
    put32be(track, len(data))
    track += data
    return track


def timecents(seconds):
    if seconds <= 0.001:
        return -12000
    return clamp(-12000, qround(1200.0 * math.log2(seconds)), 8000)


class Sample:
    """pcm: signed 16 bit little endian samples"""
    __slots__ = ('pcm', 'rate', 'loop', 'loop_start', 'root_key')

    def __init__(self):
        self.pcm = b''
        self.rate = 13379
        self.loop = False
        self.loop_start = 0
        self.root_key = 60

    def valid(self):
        return len(self.pcm) > 0

    def count(self):
        return len(self.pcm) // 2


def _pcm_from_values(values):
    a = array('h', values)
    if sys.byteorder != 'little':
        a.byteswap()
    return a.tobytes()


class SoundExporter:
    def __init__(self, rom):
        self.rom = rom
        self.hoenn_cry_table_length = 0

    def bgm_names(self, song_table):
        names = {}
        count = self.count_songs(song_table)
        for i in range(count):
            header, player, tracks, voicegroup = self.song_info(song_table, i)
            if tracks > 0 and player == 0:
                names[i] = self.song_name(i, 0)
        return names

    def song_files(self, song_table):
        """song id -> (folder in Audio/, file name) of all exported songs"""
        files = {}
        count = self.count_songs(song_table)
        for i in range(count):
            header, player, tracks, voicegroup = self.song_info(song_table, i)
            if tracks > 0:
                files[i] = ("BGM" if player == 0 else "SE", self.song_name(i, player))
        return files

    @staticmethod
    def song_name(index, player):
        return ("song_%03d" if player == 0 else "se_%03d") % index

    def is_ram_pointer(self, pos):
        v = self.rom.read32(pos) & 0xFFFFFFFF
        return (v & 0xFF000000) in (0x03000000, 0x02000000)

    # ---- tables ----

    def validate_song_header(self, offset):
        rom = self.rom
        if offset < 0 or offset + 8 > rom.n:
            return False
        tracks = rom.read8(offset)
        if tracks > 16:
            return False
        if tracks == 0:
            return True
        if rom.read_offset(offset + 4) < 0:
            return False
        for i in range(tracks):
            track = rom.read_offset(offset + 8 + 4 * i)
            if track < 0:
                return False
            if rom.read8(track) < 0x80:
                return False
        return True

    def count_songs(self, offset):
        rom = self.rom
        n = 0
        if offset < 0:
            return 0
        while n < 4096:
            e = offset + 8 * n
            if rom.read16(e + 4) > 31 or rom.read16(e + 6) > 31:
                break
            if not self.validate_song_header(rom.read_offset(e)):
                break
            n += 1
        return n

    def find_song_table(self):
        return _cached(self.rom, 'song_table', self._find_song_table)

    def _find_song_table(self):
        rom = self.rom
        tops = rom.d[3::4]  # highest byte of every aligned word
        n_rom = rom.n
        best = -1
        best_n = 0
        for m in re.finditer(b'(?=[\x02\x03][\x02\x03])', tops):
            pos = 4 * m.start()
            if not (pos + 64 < n_rom):
                break
            if pos >= 12 and self.is_ram_pointer(pos - 12) and self.is_ram_pointer(pos - 8):
                continue
            players = 0
            while (players < 32 and self.is_ram_pointer(pos + 12 * players) and self.is_ram_pointer(pos + 12 * players + 4)
                   and rom.read8(pos + 12 * players + 8) <= 16):
                players += 1
            if players < 2:
                continue
            table = pos + 12 * players
            n = self.count_songs(table)
            if n > best_n:
                best_n = n
                best = table
        if best_n >= 20:
            return best
        min_pos = 0
        for pos, _ in rom.pointer_list():
            if pos < min_pos:
                continue
            if not (pos + 16 < n_rom):
                break
            if pos >= 8 and self.count_songs(pos - 8) > 0:
                continue
            n = self.count_songs(pos)
            if n > best_n:
                best_n = n
                best = pos
            if n > 0:
                min_pos = pos + 8 * (n - 1) + 4
        return best if best_n >= 20 else -1

    def count_cries(self, offset):
        rom = self.rom
        n = 0
        if offset < 0:
            return 0
        first_type = rom.read8(offset)
        while n < 4096:
            e = offset + 12 * n
            t = rom.read8(e)
            if t != first_type and t != 0x00 and t != 0x08:
                break
            if rom.read8(e + 1) != 60:
                break
            if rom.read_offset(e + 4) < 0:
                break
            if rom.read8(e + 8) != 0xFF or rom.read8(e + 10) != 0xFF:
                break
            n += 1
        return n

    def find_cry_table(self):
        return _cached(self.rom, 'cry_table', self._find_cry_table)

    def _find_cry_table(self):
        rom = self.rom
        best = -1
        best_n = 0
        min_pos = 0
        for m in re.finditer(b'\x20\x3c', rom.d):
            pos = m.start()
            if pos % 4 or pos < min_pos:
                continue
            if not (pos + 12 < rom.n):
                break
            if pos >= 12 and rom.read8(pos - 12) == 0x20 and self.count_cries(pos - 12) > 0:
                continue
            n = self.count_cries(pos)
            if n > best_n:
                best_n = n
                best = pos
            if n > 0:
                min_pos = pos + 12 * (n - 1) + 4
        return best if best_n >= 50 else -1

    def find_hoenn_cry_id_table(self, cry_count, species_count, direct_species):
        rom = self.rom
        d = rom.d
        length = rom.n
        ident = b''.join(struct.pack('<H', i + 1) for i in range(30))
        dex_tables = []
        i = d.find(ident)
        while i >= 0:
            if i % 2 == 0 and i + 64 < length:
                dex_tables.append((i, i + 2 * species_count))
            i = d.find(ident, i + 1)

        best = -1
        best_n = 0
        best_score = -1
        # candidates: even positions with a u16 value in [100, cry_count)
        alts = []
        hb = 0
        while hb * 256 <= cry_count - 1:
            lo = max(100 - hb * 256, 0)
            hi = min(cry_count - 1 - hb * 256, 255)
            if lo <= hi:
                alts.append(b'[' + re.escape(bytes([lo])) + b'-' + re.escape(bytes([hi])) + b']' + re.escape(bytes([hb])))
            hb += 1
        if alts:
            pattern = re.compile(b'(?=' + b'|'.join(alts) + b')')
            min_pos = 0
            for m in pattern.finditer(d):
                pos = m.start()
                if pos % 2 or pos < min_pos:
                    continue
                if not (pos + 200 < length):
                    break
                n = 0
                mn = 0xFFFF
                mx = 0
                seen = set()
                while pos + 2 * n < length and n < species_count:
                    v = rom.read16(pos + 2 * n)
                    if v >= cry_count or v < 100 or v in seen:
                        break
                    seen.add(v)
                    mn = min(mn, v)
                    mx = max(mx, v)
                    n += 1
                if n < 50 or (mx - mn + 1) - n > 10:
                    min_pos = pos + 2 * max(0, n - 1) + 2
                    continue
                in_dex = any(a <= pos < b for a, b in dex_tables)
                if not in_dex:
                    score = (2 if mn == direct_species else 0) + (1 if abs(mn - direct_species) <= 1 else 0)
                    if score > best_score or (score == best_score and n > best_n):
                        best_score = score
                        best_n = n
                        best = pos
                min_pos = pos + 2 * (n - 1) + 2
        self.hoenn_cry_table_length = best_n
        return best

    def cry_id(self, species, hoenn_table, species_count):
        if hoenn_table >= 0:
            hoenn_start = species_count - self.hoenn_cry_table_length
            if hoenn_start <= species < species_count:
                return self.rom.read16(hoenn_table + 2 * (species - hoenn_start))
        return species - 1

    # ---- samples ----

    def wave_data(self, offset):
        rom = self.rom
        s = Sample()
        if offset < 0 or offset + 16 > rom.n:
            return s
        typ = rom.read16(offset)
        status = rom.read16(offset + 2)
        freq = rom.read32(offset + 4) & 0xFFFFFFFF
        loop_start = rom.read32(offset + 8)
        size = rom.read32(offset + 12)
        if size <= 0 or size > 0x400000 or offset + 16 + (size * 33 // 64 if typ == 1 else size) > rom.n + 64:
            return s
        if typ != 0 and typ != 1:
            return s
        s.rate = clamp(1000, freq // 1024, 96000)
        s.loop = (status & 0xC000) != 0
        s.loop_start = clamp(0, loop_start, size - 1)
        start = offset + 16
        available = rom.n - offset - 16
        if typ == 0:
            raw = rom.d[start:start + min(size, available)]
            pcm = bytearray(2 * size)
            pcm[1:2 * len(raw):2] = raw
            s.pcm = bytes(pcm)
        else:
            d = rom.d
            out = bytearray(size)
            i = 0
            j = 0
            while j < size and i < available:
                base = to_int8(d[start + i])
                i += 1
                out[j] = base & 0xFF
                j += 1
                if j >= size or i >= available:
                    break
                base = to_int8(base + DELTA_TABLE[d[start + i] & 0xF])
                out[j] = base & 0xFF
                j += 1
                i += 1
                k = 0
                while k < 31 and j < size and i < available:
                    b = d[start + i]
                    base = to_int8(base + DELTA_TABLE[(b >> 4) & 0xF])
                    out[j] = base & 0xFF
                    j += 1
                    if j >= size:
                        break
                    base = to_int8(base + DELTA_TABLE[b & 0xF])
                    out[j] = base & 0xFF
                    j += 1
                    i += 1
                    k += 1
            pcm = bytearray(2 * j)
            pcm[1::2] = out[:j]
            s.pcm = bytes(pcm)
        return s

    @staticmethod
    def to_wav(sample):
        fmt = bytearray()
        put16(fmt, 1)
        put16(fmt, 1)
        put32(fmt, sample.rate)
        put32(fmt, sample.rate * 2)
        put16(fmt, 2)
        put16(fmt, 16)
        body = bytearray(b'WAVE')
        body += riff_chunk(b'fmt ', fmt)
        body += riff_chunk(b'data', sample.pcm)
        return bytes(riff_chunk(b'RIFF', body))

    # ---- songs -> MIDI ----

    def song_info(self, song_table, index):
        rom = self.rom
        e = song_table + 8 * index
        header = rom.read_offset(e)
        player = rom.read16(e + 4)
        tracks = 0
        voicegroup = -1
        if header >= 0:
            tracks = rom.read8(header)
            voicegroup = rom.read_offset(header + 4)
        return header, player, tracks, voicegroup

    def song_to_midi(self, song_table, index, map_voice=None):
        rom = self.rom
        n_rom = rom.n
        header, player, ntracks, voicegroup = self.song_info(song_table, index)
        conductor = []
        tracks = []
        end_tick = 0
        loop_tick = -1

        for t in range(ntracks):
            channel = t if t < 9 else min(15, t + 1)
            ev = []

            def add(tick, order, *b):
                ev.append((tick, order, bytes(x & 0xFF for x in b)))
            add(0, 1, 0xB0 | channel, 7, 100)

            pos = rom.read_offset(header + 8 + 4 * t)
            tick = 0
            running = 0
            key = 60
            velocity = 127
            keyshift = 0
            call_stack = []
            repeat_stack = []
            visited = {}
            ties = {}
            done = False
            steps = 0

            while not done and 0 <= pos < n_rom:
                if not steps < 200000:
                    break
                steps += 1
                if not tick < 24 * 4 * 2000:
                    break
                if not call_stack and pos not in visited:
                    visited[pos] = tick
                cmd = rom.read8(pos)
                if cmd < 0x80:
                    if running == 0:
                        pos += 1
                        continue
                    cmd = running
                else:
                    pos += 1
                    if cmd >= 0xBD:
                        running = cmd

                if 0x80 <= cmd <= 0xB0:
                    tick += CLOCK_TABLE[cmd - 0x80]
                    continue
                if cmd >= 0xCF:
                    length = None
                    if rom.read8(pos) < 0x80:
                        key = rom.read8(pos)
                        pos += 1
                        if rom.read8(pos) < 0x80:
                            velocity = rom.read8(pos)
                            pos += 1
                            if cmd != 0xCF and rom.read8(pos) < 0x80:
                                gate = rom.read8(pos)
                                pos += 1
                                length = CLOCK_TABLE[cmd - 0xCF] + gate
                    if length is None:
                        length = -1 if cmd == 0xCF else CLOCK_TABLE[cmd - 0xCF]
                    midi_key = clamp(0, key + keyshift, 127)
                    add(tick, 2, 0x90 | channel, midi_key, max(1, velocity))
                    if length >= 0:
                        add(tick + length, 0, 0x80 | channel, midi_key, 0)
                    else:
                        ties[midi_key] = ties.get(midi_key, 0) + 1
                    continue

                if cmd == 0xB1:  # FINE
                    done = True
                elif cmd == 0xB2:  # GOTO
                    target = rom.read_offset(pos)
                    if target < 0:
                        done = True
                    elif target in visited:
                        if loop_tick < 0 or t == 0:
                            loop_tick = visited[target]
                        done = True
                    else:
                        pos = target
                elif cmd == 0xB3:  # PATT
                    target = rom.read_offset(pos)
                    if target < 0 or len(call_stack) >= 3:
                        pos += 4
                    else:
                        call_stack.append(pos + 4)
                        repeat_stack.append(1)
                        pos = target
                elif cmd == 0xB4:  # PEND
                    if call_stack:
                        pos = call_stack.pop()
                        repeat_stack.pop()
                elif cmd == 0xB5:  # REPT
                    count = rom.read8(pos)
                    target = rom.read_offset(pos + 1)
                    pos += 5
                    if target >= 0 and count != 0 and len(call_stack) < 3:
                        call_stack.append(pos)
                        repeat_stack.append(1)
                        pos = target
                elif cmd == 0xB9:  # MEMACC
                    pos += 3
                elif cmd == 0xBB:  # TEMPO
                    bpm = max(1, rom.read8(pos) * 2)
                    pos += 1
                    us = 60000000 // bpm
                    conductor.append((tick, 1, bytes((0xFF, 0x51, 0x03, (us >> 16) & 0xFF, (us >> 8) & 0xFF, us & 0xFF))))
                elif cmd == 0xBC:  # KEYSH
                    keyshift = to_int8(rom.read8(pos))
                    pos += 1
                elif cmd == 0xBD:  # VOICE
                    voice = rom.read8(pos)
                    pos += 1
                    slot = map_voice(voicegroup + 12 * voice) if (map_voice is not None and voicegroup >= 0) else -1
                    if slot >= 0:
                        add(tick, 1, 0xB0 | channel, 0, (slot >> 7) & 0x7F)
                        add(tick, 1, 0xC0 | channel, slot & 0x7F)
                    else:
                        add(tick, 1, 0xC0 | channel, voice)
                elif cmd == 0xBE:  # VOL
                    add(tick, 1, 0xB0 | channel, 7, rom.read8(pos))
                    pos += 1
                elif cmd == 0xBF:  # PAN
                    add(tick, 1, 0xB0 | channel, 10, rom.read8(pos))
                    pos += 1
                elif cmd == 0xC0:  # BEND
                    v = clamp(0, (rom.read8(pos) - 64) * 128 + 8192, 16383)
                    pos += 1
                    add(tick, 1, 0xE0 | channel, v & 0x7F, v >> 7)
                elif cmd == 0xC1:  # BENDR
                    rng = rom.read8(pos)
                    pos += 1
                    add(tick, 1, 0xB0 | channel, 101, 0)
                    add(tick, 1, 0xB0 | channel, 100, 0)
                    add(tick, 1, 0xB0 | channel, 6, rng)
                elif cmd == 0xC4:  # MOD
                    add(tick, 1, 0xB0 | channel, 1, rom.read8(pos))
                    pos += 1
                elif cmd in (0xBA, 0xC2, 0xC3, 0xC5, 0xC8):
                    pos += 1
                elif cmd == 0xCD:  # XCMD
                    pos += 2
                elif cmd == 0xCE:  # EOT
                    if rom.read8(pos) < 0x80:
                        key = rom.read8(pos)
                        pos += 1
                    midi_key = clamp(0, key + keyshift, 127)
                    if ties.get(midi_key, 0) > 0:
                        ties[midi_key] -= 1
                        add(tick, 0, 0x80 | channel, midi_key, 0)
            for k in sorted(ties):
                for _ in range(ties[k]):
                    add(tick, 0, 0x80 | channel, k, 0)
            end_tick = max(end_tick, tick)
            tracks.append(midi_track(ev, tick))

        if loop_tick >= 0:
            conductor.append((loop_tick, 1, bytes((0xB0, 111, 0))))
            conductor.append((loop_tick, 1, bytes((0xFF, 0x06, 9)) + b'loopStart'))

        midi = bytearray(b'MThd')
        put32be(midi, 6)
        put16be(midi, 1)
        put16be(midi, len(tracks) + 1)
        put16be(midi, MIDI_DIVISION)
        midi += midi_track(conductor, end_tick)
        for tr in tracks:
            midi += tr
        return bytes(midi)

    # ---- SoundFont ----

    def tone_key(self, tone):
        return self.rom.read_bytes(tone, 12)

    def build_soundfont(self, slot_tones, name):
        rom = self.rom
        samples = []          # (name, Sample)
        sample_cache = {}
        instruments = []      # (name, [zone gens])
        instrument_cache = {}
        presets = []          # (name, bank, program, zones)

        GEN_PAN, GEN_ATTACK, GEN_DECAY, GEN_SUSTAIN, GEN_RELEASE = 17, 34, 36, 37, 38
        GEN_INSTRUMENT, GEN_KEYRANGE, GEN_ATTENUATION, GEN_COARSE = 41, 43, 48, 51
        GEN_SAMPLE, GEN_MODES, GEN_SCALE, GEN_ROOTKEY = 53, 54, 56, 58

        def synth_sample(key, make):
            if key in sample_cache:
                return sample_cache[key]
            s = make()
            if not s.valid():
                return -1
            samples.append((key, s))
            sample_cache[key] = len(samples) - 1
            return len(samples) - 1

        def tone_valid(tone):
            typ = rom.read8(tone)
            base = typ & 0x07
            if typ & 0xC0:
                return False
            if base == 0:
                return rom.read_offset(tone + 4) >= 0 and rom.read16(rom.read_offset(tone + 4)) <= 1
            if base == 3:
                return rom.read_offset(tone + 4) >= 0
            return base <= 4

        def make_square(duty):
            def f():
                s = Sample()
                high = [4, 8, 16, 24]
                vals = []
                for _ in range(8):
                    for i in range(32):
                        vals.append(6000 if i < high[duty] else -6000)
                s.pcm = _pcm_from_values(vals)
                s.rate = 8372
                s.loop = True
                s.loop_start = 0
                return s
            return f

        def make_wave(wave):
            def f():
                s = Sample()
                vals = []
                for _ in range(8):
                    for i in range(32):
                        b = rom.read8(wave + i // 2)
                        v = (b & 0xF) if (i & 1) else (b >> 4)
                        vals.append((v - 8) * 1400)
                s.pcm = _pcm_from_values(vals)
                s.rate = 8372
                s.loop = True
                s.loop_start = 0
                return s
            return f

        def make_noise(period):
            def f():
                s = Sample()
                vals = []
                lfsr = 0x7FFF
                for _ in range(16384):
                    bit = (lfsr ^ (lfsr >> 1)) & 1
                    lfsr = ((lfsr >> 1) | (bit << 14)) & 0xFFFF
                    if period:
                        lfsr = ((lfsr & ~0x40) | (bit << 6)) & 0xFFFF
                    vals.append(5000 if (lfsr & 1) else -5000)
                s.pcm = _pcm_from_values(vals)
                s.rate = 32768
                s.loop = True
                s.loop_start = 0
                return s
            return f

        def instrument_for(tone):
            if tone in instrument_cache:
                return instrument_cache[tone]
            typ = rom.read8(tone)
            base = typ & 0x07
            sample = -1
            fixed = False
            if base == 0:
                wav = rom.read_offset(tone + 4)
                sample = synth_sample("ds_%s" % hexs(wav), lambda: self.wave_data(wav))
                fixed = (typ & 0x08) != 0
            elif base in (1, 2):
                duty = rom.read32(tone + 4) & 3
                sample = synth_sample("square_%d" % duty, make_square(duty))
            elif base == 3:
                wave = rom.read_offset(tone + 4)
                sample = synth_sample("wave_%s" % hexs(wave), make_wave(wave))
            elif base == 4:
                period = rom.read32(tone + 4) & 1
                sample = synth_sample("noise_%d" % period, make_noise(period))
            if sample < 0:
                return -1

            a, dc, su, r = rom.read8(tone + 8), rom.read8(tone + 9), rom.read8(tone + 10), rom.read8(tone + 11)
            if base == 0:
                attack = 0 if a >= 255 else (4.0 if a == 0 else (255.0 / a) / 60.0)
                decay = 0 if (dc == 0 or su >= 255) else math.log(max(1, su) / 255.0) / math.log(max(1, dc) / 256.0) / 60.0
                sustain_cb = 1440 if su == 0 else clamp(0, int(200.0 * math.log10(255.0 / su)), 1440)
                release = 0 if r == 0 else (10.0 if r >= 255 else math.log(1.0 / 255.0) / math.log(r / 256.0) / 60.0)
            else:
                attack = a * 0.06
                decay = dc * 0.25 * (1.0 - (su & 0xF) / 15.0)
                sustain_cb = 1440 if (su & 0xF) == 0 else clamp(0, int(200.0 * math.log10(15.0 / (su & 0xF))), 1440)
                release = r * 0.12

            gens = []
            pan = rom.read8(tone + 3)
            if base == 0 and (pan & 0x80):
                gens.append((GEN_PAN, clamp(-500, cdiv(((pan & 0x7F) - 64) * 500, 64), 500)))
            gens.append((GEN_ATTACK, timecents(attack)))
            gens.append((GEN_DECAY, timecents(decay)))
            gens.append((GEN_SUSTAIN, sustain_cb))
            gens.append((GEN_RELEASE, timecents(min(release, 20.0))))
            if base != 0:
                gens.append((GEN_ATTENUATION, 30))
            if fixed:
                gens.append((GEN_SCALE, 0))
            gens.append((GEN_ROOTKEY, 60))
            gens.append((GEN_MODES, 1 if samples[sample][1].loop else 0))
            gens.append((GEN_SAMPLE, sample))
            instruments.append(("tone_%s" % hexs(tone), [gens]))
            instrument_cache[tone] = len(instruments) - 1
            return len(instruments) - 1

        for slot in sorted(slot_tones):
            bank = slot >> 7
            program = slot & 0x7F
            tone = slot_tones[slot]
            if tone < 0 or tone + 12 > rom.n:
                continue
            typ = rom.read8(tone)
            zones = []
            if typ == 0x80:
                sub = rom.read_offset(tone + 4)
                if sub < 0:
                    continue
                for k in range(128):
                    subtone = sub + 12 * k
                    if not tone_valid(subtone):
                        continue
                    inst = instrument_for(subtone)
                    if inst < 0:
                        continue
                    subtype = rom.read8(subtone)
                    z = [(GEN_KEYRANGE, k | (k << 8))]
                    if not ((subtype & 0x07) == 0 and (subtype & 0x08)):
                        z.append((GEN_SCALE, -100))
                        z.append((GEN_COARSE, rom.read8(subtone + 1) - 60))
                    z.append((GEN_INSTRUMENT, inst))
                    zones.append(z)
            elif typ == 0x40:
                sub = rom.read_offset(tone + 4)
                table = rom.read_offset(tone + 8)
                if sub < 0 or table < 0:
                    continue
                k = 0
                while k < 128:
                    index = rom.read8(table + k)
                    lo = k
                    while k < 128 and rom.read8(table + k) == index:
                        k += 1
                    subtone = sub + 12 * index
                    if index > 127 or not tone_valid(subtone):
                        continue
                    inst = instrument_for(subtone)
                    if inst < 0:
                        continue
                    zones.append([(GEN_KEYRANGE, lo | ((k - 1) << 8)), (GEN_INSTRUMENT, inst)])
            elif tone_valid(tone):
                inst = instrument_for(tone)
                if inst < 0:
                    continue
                zones.append([(GEN_INSTRUMENT, inst)])
            if zones:
                presets.append(("tone_%s" % hexs(tone), bank, program, zones))

        smpl = bytearray()
        shdr = bytearray()
        for sname, s in samples:
            start = len(smpl) // 2
            smpl += s.pcm
            end = len(smpl) // 2
            smpl += bytes(92)
            put_name(shdr, sname, 20)
            put32(shdr, start)
            put32(shdr, end)
            put32(shdr, start + s.loop_start if s.loop else start)
            put32(shdr, end if s.loop else min(end, start + 1))
            put32(shdr, s.rate)
            shdr += bytes((60, 0))
            put16(shdr, 0)
            put16(shdr, 1)
        put_name(shdr, "EOS", 20)
        shdr += bytes(26)

        inst, ibag, igen, imod = bytearray(), bytearray(), bytearray(), bytearray()
        bag = 0
        gen = 0
        for iname, izones in instruments:
            put_name(inst, iname, 20)
            put16(inst, bag)
            for z in izones:
                put16(ibag, gen)
                put16(ibag, 0)
                bag += 1
                for oper, amount in z:
                    put16(igen, oper)
                    put16(igen, amount & 0xFFFF)
                    gen += 1
        put_name(inst, "EOI", 20)
        put16(inst, bag)
        put16(ibag, gen)
        put16(ibag, 0)
        put32(igen, 0)
        imod += bytes(10)

        phdr, pbag, pgen, pmod = bytearray(), bytearray(), bytearray(), bytearray()
        bag = 0
        gen = 0
        for pname, bank, program, zones in presets:
            put_name(phdr, pname, 20)
            put16(phdr, program)
            put16(phdr, bank)
            put16(phdr, bag)
            put32(phdr, 0)
            put32(phdr, 0)
            put32(phdr, 0)
            for z in zones:
                put16(pbag, gen)
                put16(pbag, 0)
                bag += 1
                for oper, amount in z:
                    put16(pgen, oper)
                    put16(pgen, amount & 0xFFFF)
                    gen += 1
        put_name(phdr, "EOP", 20)
        put16(phdr, 0)
        put16(phdr, 0)
        put16(phdr, bag)
        put32(phdr, 0)
        put32(phdr, 0)
        put32(phdr, 0)
        put16(pbag, gen)
        put16(pbag, 0)
        put32(pgen, 0)
        pmod += bytes(10)

        info = bytearray()
        ifil = bytearray()
        put16(ifil, 2)
        put16(ifil, 1)
        info += riff_chunk(b'ifil', ifil)
        info += riff_chunk(b'isng', b'EMU8000\x00')
        nm = bytearray(name.encode('latin-1', 'replace'))
        nm += b'\x00'
        if len(nm) & 1:
            nm += b'\x00'
        info += riff_chunk(b'INAM', nm)

        pdta = bytearray()
        for cid, data in ((b'phdr', phdr), (b'pbag', pbag), (b'pmod', pmod), (b'pgen', pgen), (b'inst', inst),
                          (b'ibag', ibag), (b'imod', imod), (b'igen', igen), (b'shdr', shdr)):
            pdta += riff_chunk(cid, data)

        body = bytearray(b'sfbk')
        body += list_chunk(b'INFO', info)
        body += list_chunk(b'sdta', riff_chunk(b'smpl', smpl))
        body += list_chunk(b'pdta', pdta)
        return bytes(riff_chunk(b'RIFF', body))

    # ---- export ----

    def export_audio(self, output_dir, species_names, songs, cries, progress=None, song_table=-1, cry_table=-1):
        rom = self.rom
        bgm = {}
        out = output_dir
        if not out.endswith('/'):
            out += '/'

        if songs:
            table = song_table if song_table >= 0 else self.find_song_table()
            count = self.count_songs(table)
            mkpath(out + "Audio/BGM")
            mkpath(out + "Audio/SE")
            key_to_slot = {}
            slot_tones = {}

            def collect(tone):
                key = self.tone_key(tone)
                if key not in key_to_slot and len(key_to_slot) < 128 * 128:
                    slot = len(key_to_slot)
                    key_to_slot[key] = slot
                    slot_tones[slot] = tone
                return key_to_slot.get(key, -1)

            # the slot of a tone never changes once it is assigned, so the
            # MIDI files of the collecting pass are the final ones
            midis = {}
            for i in range(count):
                header, player, tracks, voicegroup = self.song_info(table, i)
                if tracks == 0:
                    continue
                midis[i] = self.song_to_midi(table, i, collect)
            for i in range(count):
                header, player, tracks, voicegroup = self.song_info(table, i)
                if tracks == 0:
                    continue
                if progress and i % 20 == 0:
                    progress("Converting song %d / %d" % (i, count), i, count)
                name = self.song_name(i, player)
                write_file(out + ("Audio/BGM/" if player == 0 else "Audio/SE/") + name + ".mid", midis[i])
                if player == 0:
                    bgm[i] = name
            if progress:
                progress("Building SoundFont", count, count)
            write_file(out + "soundfont_gba.sf2", self.build_soundfont(slot_tones, "YaRHT2 " + rom.game_title()))

        if cries:
            table = cry_table if cry_table >= 0 else self.find_cry_table()
            count = self.count_cries(table)
            species_count = len(species_names)
            direct = 1
            while direct < species_count and species_names[direct] != '':
                direct += 1
            hoenn = self.find_hoenn_cry_id_table(count, species_count, direct - 1) if direct < species_count else -1
            mkpath(out + "Audio/SE/Cries")
            for s in range(1, species_count):
                if species_names[s] == '':
                    continue
                cid = self.cry_id(s, hoenn, species_count)
                if cid < 0 or cid >= count:
                    continue
                sample = self.wave_data(rom.read_offset(table + 12 * cid + 4))
                if not sample.valid():
                    continue
                write_file(out + "Audio/SE/Cries/" + species_names[s] + ".wav", self.to_wav(sample))
                if progress and s % 50 == 0:
                    progress("Exporting cry %d / %d" % (s, species_count), s, species_count)
        return bgm


# =====================================================================
# GBA palettes / images
# =====================================================================

def _bit_convert(v):
    return 255 * v // 31


def gba_color(v):
    return (_bit_convert(v & 0x1F), _bit_convert((v >> 5) & 0x1F), _bit_convert((v >> 10) & 0x1F), 255)


def gba_palette(rom, offset, compressed=False):
    """16 colors, color 0 is transparent"""
    data = rom.decompress(offset) if compressed else rom.read_bytes(offset, 32)
    colors = [(0, 0, 0, 0)]
    for i in range(1, 16):
        v = 0
        if 2 * i + 1 < len(data):
            v = data[2 * i] | (data[2 * i + 1] << 8)
        colors.append(gba_color(v))
    return colors


_LO_NIBBLE = bytes(b & 0xF for b in range(256))
_HI_NIBBLE = bytes(b >> 4 for b in range(256))


def gba_image(rom, palette, offset, w, h, compressed=True):
    """4bpp, 8x8 tiles stored row by row"""
    img = Image(w, h, palette)
    by_max = h >> 3
    bx_max = w >> 3
    needed = 32 * by_max * bx_max
    data = rom.decompress(offset) if compressed else rom.read_bytes(offset, needed)
    length = len(data)
    pix = img.pix
    row = bytearray(8)
    c = 0
    for by in range(by_max):
        for bx in range(bx_max):
            for y in range(8):
                if c + 4 > length:
                    # partial row: pixel by pixel until the data ends
                    for x in range(4):
                        if c >= length:
                            return img
                        o = (8 * by + y) * w + 8 * bx + 2 * x
                        pix[o] = data[c] & 0xF
                        pix[o + 1] = data[c] >> 4
                        c += 1
                    continue
                q = data[c:c + 4]
                row[0::2] = q.translate(_LO_NIBBLE)
                row[1::2] = q.translate(_HI_NIBBLE)
                o = (8 * by + y) * w + 8 * bx
                pix[o:o + 8] = row
                c += 4
    return img


# =====================================================================
# TilesetExporter
# =====================================================================

class RenderedPair:
    __slots__ = ('primary', 'secondary', 'primary_slots', 'slot_count', 'attributes', 'top_empty',
                 'bottom', 'top', '_combined')

    def combined(self):
        if self._combined is None:
            c = Image(self.bottom.w, self.bottom.h, self.bottom.pal, bytearray(self.bottom.pix))
            c.draw(self.top, 0, 0)
            self._combined = c
        return self._combined


class TilesetExporter:
    def __init__(self, path):
        self.path = path
        self.engine = EngineInfo()
        self.primary_tilesets = {}
        self.secondary_tilesets = {}
        self.secondaries_to_primary = {}  # primary -> [secondaries], most recently inserted first
        self.render_cache = {}

    def set_engine(self, engine):
        self.engine = engine

    def get_tileset(self, rom, offset):
        if offset < 0:
            return
        if offset in self.primary_tilesets or offset in self.secondary_tilesets:
            return
        compressed = rom.read8(offset) > 0
        primary = rom.read8(offset + 1) == 0
        t = {
            "offset": offset,
            "compressed": compressed,
            "primary": primary,
            "image_offset": rom.read_offset(offset + 4),
            "palette_offset": rom.read_offset(offset + 8),
            "blocks_offset": rom.read_offset(offset + 12),
            "unknown_offset": rom.read_offset(offset + 16),
            "block_metadata_offset": rom.read_offset(offset + 20),
        }
        attributes_offset = -1
        if self.engine.engine != ENGINE_UNKNOWN:
            attributes_offset = rom.read_offset(offset + self.engine.attributes_field)
        t["attributes_offset"] = attributes_offset
        if primary:
            self.primary_tilesets[offset] = t
        else:
            self.secondary_tilesets[offset] = t

    def tileset_info(self, offset):
        if offset in self.primary_tilesets:
            return self.primary_tilesets[offset]
        return self.secondary_tilesets.get(offset, {})

    def metatile_count(self, tileset, primary):
        e = self.engine
        mx = 2048
        if e.engine != ENGINE_UNKNOWN:
            mx = e.primary_metatiles if primary else e.total_metatiles - e.primary_metatiles
        blocks = tileset.get("blocks_offset", 0)
        if e.engine != ENGINE_UNKNOWN:
            attr = tileset.get("attributes_offset", 0)
            count = cdiv(attr - blocks, 16)
            if 0 < count <= mx:
                return count
        a = cdiv(tileset.get("block_metadata_offset", 0) - blocks, 16)
        b = cdiv(tileset.get("unknown_offset", 0) - blocks, 16)
        if a <= 0 and b > 0:
            tiles = b
        elif b <= 0 and a > 0:
            tiles = a
        elif a <= 0 and b <= 0:
            tiles = mx
        else:
            tiles = min(a, b)
        return min(tiles, mx)

    def tile_data(self, rom, tileset, max_tiles):
        if tileset.get("compressed", False):
            data = rom.decompress(tileset.get("image_offset", 0))
        else:
            data = rom.read_bytes(tileset.get("image_offset", 0), 32 * max_tiles if max_tiles > 0 else 0xFFFF >> 1)
        if max_tiles > 0 and len(data) > 32 * max_tiles:
            data = data[:32 * max_tiles]
        return data

    def get_palettes(self, rom, t1, t2):
        colors = [(0, 0, 0, 0)] * 256
        pal1 = t1.get("palette_offset", 0)
        pal2 = t2.get("palette_offset", 0)
        if self.engine.engine != ENGINE_UNKNOWN:
            primary_palettes = self.engine.primary_palettes
        else:
            primary_palettes = 0
            while primary_palettes < 7:
                o = pal1 + 32 * primary_palettes
                c1, c2, c3, c4 = rom.read16(o + 2), rom.read16(o + 4), rom.read16(o + 6), rom.read16(o + 8)
                if c1 == c2 and c2 == c3 and c3 == c4:
                    break
                primary_palettes += 1
        for p in range(16):
            base = (pal1 if p < primary_palettes else pal2) + 32 * p
            for c in range(1, 16):
                colors[16 * p + c] = gba_color(rom.read16(base + 2 * c))
        return colors

    def render_pair(self, rom, primary_offset, secondary_offset):
        key = (primary_offset, secondary_offset)
        if key in self.render_cache:
            return self.render_cache[key]
        if primary_offset not in self.primary_tilesets and primary_offset not in self.secondary_tilesets:
            self.get_tileset(rom, primary_offset)
        if secondary_offset not in self.primary_tilesets and secondary_offset not in self.secondary_tilesets:
            self.get_tileset(rom, secondary_offset)
        t1 = self.tileset_info(primary_offset)
        t2 = self.tileset_info(secondary_offset)
        e = self.engine

        r = RenderedPair()
        r.primary = primary_offset
        r.secondary = secondary_offset
        r._combined = None

        known = e.engine != ENGINE_UNKNOWN
        tiles = (self.tile_data(rom, t1, e.primary_tiles if known else 0),
                 self.tile_data(rom, t2, e.total_tiles - e.primary_tiles if known else 0))
        primary_tiles = e.primary_tiles if known else 16 * (cdiv(len(tiles[0]) - 1, 16 * 32) + 1)

        count1 = self.metatile_count(t1, True)
        count2 = self.metatile_count(t2, False)
        primary_slots = e.primary_metatiles if known else 8 * ((count1 + 7) // 8)
        r.primary_slots = primary_slots
        r.slot_count = 8 * ((primary_slots + count2 + 7) // 8)

        pal = self.get_palettes(rom, t1, t2)
        r.bottom = Image(128, 2 * r.slot_count, pal)
        r.top = Image(128, 2 * r.slot_count, pal)
        r.attributes = [0] * r.slot_count
        r.top_empty = [True] * r.slot_count

        # palette index tables: color 0 -> 0 (transparent), c -> 16 * p + c
        pal_tables = [bytes([0] + [16 * p + c for c in range(1, 16)] + [0] * 240) for p in range(16)]
        tile_cache = {}

        def tile_rows(entry):
            rows = tile_cache.get(entry)
            if rows is not None:
                return rows
            n = entry & 0x3FF
            xflip = entry & 0x400
            yflip = entry & 0x800
            p = (entry >> 12) & 0xF
            if n < primary_tiles:
                src, idx = tiles[0], n
            else:
                src, idx = tiles[1], n - primary_tiles
            if 32 * idx + 32 > len(src):
                rows = False
            else:
                rows = []
                tab = pal_tables[p]
                row = bytearray(8)
                for y in range(8):
                    q = src[32 * idx + 4 * y:32 * idx + 4 * y + 4]
                    row[0::2] = q.translate(_LO_NIBBLE)
                    row[1::2] = q.translate(_HI_NIBBLE)
                    rr = bytes(row).translate(tab)
                    if xflip:
                        rr = rr[::-1]
                    rows.append(rr)
                if yflip:
                    rows.reverse()
                rows = (rows, any(any(x) for x in rows))
            tile_cache[entry] = rows
            return rows

        bottom = r.bottom.pix
        top = r.top.pix
        read16 = rom.read16
        for slot in range(r.slot_count):
            if slot < primary_slots:
                if slot >= count1:
                    continue
                index = slot
                metatiles_offset = t1.get("blocks_offset", 0)
                attr_offset = t1.get("attributes_offset", 0)
            else:
                index = slot - primary_slots
                if index >= count2:
                    continue
                metatiles_offset = t2.get("blocks_offset", 0)
                attr_offset = t2.get("attributes_offset", 0)
            if attr_offset >= 0:
                if e.attribute_size == 4:
                    r.attributes[slot] = rom.read32(attr_offset + 4 * index) & 0xFFFFFFFF
                else:
                    r.attributes[slot] = rom.read16(attr_offset + 2 * index)
            x = 16 * (slot % 8)
            y = 16 * (slot // 8)
            top_drawn = False
            base = metatiles_offset + 16 * index
            for layer, pix in ((0, bottom), (8, top)):
                for i in range(4):
                    t = tile_rows(read16(base + layer + 2 * i))
                    if not t:
                        continue
                    rows, drawn = t
                    if layer:
                        top_drawn = top_drawn or drawn
                    o = (y + 8 * (i >> 1)) * 128 + x + 8 * (i & 1)
                    for rr in rows:
                        pix[o:o + 8] = rr
                        o += 128
            r.top_empty[slot] = not top_drawn

        self.render_cache[key] = r
        return r

    def render_map(self, rom, primary_offset, secondary_offset, width, height, map_data):
        pair = self.render_pair(rom, primary_offset, secondary_offset)
        # transparent pixels show the backdrop color of the GBA: color 0 of BG palette 0
        # (the first color of the primary tileset palettes)
        pal = list(pair.bottom.pal)
        pal[0] = gba_color(rom.read16(self.tileset_info(primary_offset).get("palette_offset", 0)))
        img = Image(16 * width, 16 * height, pal)
        comb = pair.combined()
        for i in range(min(width * height, len(map_data))):
            mid = map_data[i] & 0x3FF
            if mid >= pair.slot_count:
                continue
            img.draw(comb.copy(16 * (mid % 8), 16 * (mid // 8), 16, 16), 16 * (i % width), 16 * (i // width))
        return img

    def secondaries(self, primary):
        return self.secondaries_to_primary.get(primary, [])

    def generate_tilesets_individually(self, rom, layered=False):
        result = {"@mode": "layered" if layered else "individual"}
        lst = []
        infos = {}
        for primary in sorted(self.primary_tilesets):
            for secondary in self.secondaries(primary):
                pair = self.render_pair(rom, primary, secondary)
                name = hexs(primary) + "_" + hexs(secondary)
                lst.append(name)
                if layered:
                    img = Image(128, 2 * pair.slot_count * 2 + 16, pair.bottom.pal,
                                pair.bottom.pix + pair.top.pix + bytearray(128 * 16))
                else:
                    img = pair.combined()
                infos[name] = {"primary_slots": pair.primary_slots, "slot_count": pair.slot_count,
                               "attributes": list(pair.attributes), "top_empty": list(pair.top_empty)}
                img.scaled2().save(self.path + "tileset_" + name + ".png")
        result["@list"] = lst
        result["@info"] = infos
        return result


# =====================================================================
# MapExporter
# =====================================================================

_person_palette_cache = {}


class MapExporter:
    def __init__(self, path):
        if not path.endswith(os.sep):
            path += os.sep
        self.tileset_exporter = TilesetExporter(path)
        self.path = path
        self.engine = EngineInfo()

    def set_engine(self, engine):
        self.engine = engine
        self.tileset_exporter.set_engine(engine)

    def export_names_FR_LG(self, rom, offset):
        names = []
        while True:
            pos = rom.read_offset(offset)
            if not (pos > 0 and len(names) < 1024):
                break
            names.append(rom.read_text_until_ff(pos)[0])
            offset += 4
        return names

    def export_names_RU_SA_EM(self, rom, offset):
        offset += 4
        names = []
        while True:
            pos = rom.read_offset(offset)
            if not (pos > 0 and len(names) < 1024):
                break
            names.append(rom.read_text_until_ff(pos)[0])
            offset += 8
        return names

    def export_maps(self, rom, offset):
        result = []
        if offset < 0:
            return result
        groups = OffsetFinder().count_map_groups(rom, offset)
        current = offset
        for g in range(groups):
            group_addr = rom.read_offset(current)
            if group_addr < 0:
                break
            nxt = rom.read_offset(current + 4) if g + 1 < groups else -1
            nxt = nxt if nxt > 0 else rom.n
            result.append(self.export_map_group(rom, group_addr, nxt, offset))
            current += 4
        return result

    def export_map_group(self, rom, current, nxt, global_offset):
        result = []
        finder = OffsetFinder()
        while current != global_offset and current != nxt and rom.read_offset(current) != -1 and len(result) < 256:
            header = rom.read_offset(current)
            if nxt >= rom.n and not finder.validate_map_header(rom, header):
                break
            result.append(self.export_map(rom, header))
            current += 4
        return result

    def export_map(self, rom, offset):
        r = {}
        footer = rom.read_offset(offset)
        event_offset = rom.read_offset(offset + 4)
        script_offset = rom.read_offset(offset + 8)
        connection_offset = rom.read_offset(offset + 12)
        r["header_offset"] = offset
        r["map_script_offset"] = script_offset
        r["music_no"] = rom.read16(offset + 16)
        r["layout_id"] = rom.read16(offset + 18)
        r["name_index"] = rom.read8(offset + 20)
        r["cave"] = rom.read8(offset + 21)
        r["weather"] = rom.read8(offset + 22)
        r["map_type"] = rom.read8(offset + 23)
        r["battle_type"] = rom.read8(offset + 27)
        if self.engine.engine == ENGINE_FRLG:
            # bool8 bikingAllowed; u8 allowEscaping:1, allowRunning:1, showMapName:6
            r["allow_cycling"] = 1 if rom.read8(offset + 0x18) else 0
            r["show_map_name"] = (rom.read8(offset + 0x19) >> 2) & 1
        else:
            # u8 allowCycling:1, allowEscaping:1, allowRunning:1, showMapName:5
            r["allow_cycling"] = rom.read8(offset + 0x1A) & 1
            r["show_map_name"] = (rom.read8(offset + 0x1A) >> 3) & 1

        width = rom.read32(footer)
        height = rom.read32(footer + 4)
        if width < 0 or width > 0x400:
            width = 0
        if height < 0 or height > 0x400:
            height = 0
        r["width"] = width
        r["height"] = height
        border_offset = rom.read_offset(footer + 8)
        map_offset = rom.read_offset(footer + 12)
        r["border_offset"] = border_offset
        bw, bh = 2, 2
        if self.engine.engine == ENGINE_FRLG:
            bw = rom.read8(footer + 0x18)
            bh = rom.read8(footer + 0x19)
        r["border_width"] = bw
        r["border_height"] = bh

        ts1 = rom.read_offset(footer + 16)
        ts2 = rom.read_offset(footer + 20)
        r["tileset1_offset"] = ts1
        r["tileset2_offset"] = ts2
        te = self.tileset_exporter
        te.get_tileset(rom, ts1)
        te.get_tileset(rom, ts2)
        lst = te.secondaries_to_primary.setdefault(ts1, [])
        if ts2 not in lst:
            lst.insert(0, ts2)

        num_persons = rom.read8(event_offset)
        num_warps = rom.read8(event_offset + 1)
        num_scripts = rom.read8(event_offset + 2)
        num_signs = rom.read8(event_offset + 3)
        person_offset = rom.read_offset(event_offset + 4)
        warp_offset = rom.read_offset(event_offset + 8)
        script_ev_offset = rom.read_offset(event_offset + 12)
        sign_offset = rom.read_offset(event_offset + 16)

        r["map_data"] = [rom.read16(map_offset + 2 * i) for i in range(height * width)]
        r["border_data"] = [rom.read16(border_offset + 2 * i) for i in range(bw * bh)] if border_offset >= 0 else []

        persons = []
        for i in range(num_persons if person_offset >= 0 else 0):
            e = person_offset + 0x18 * i
            rng = rom.read8(e + 10)
            persons.append({
                "no": rom.read8(e), "pic_no": rom.read8(e + 1), "unkonwn_param1": rom.read16(e + 2),
                "kind": rom.read8(e + 2), "x": rom.read16(e + 4), "y": rom.read16(e + 6),
                "talking_level": rom.read8(e + 8), "movement_type": rom.read8(e + 9), "movement": rng,
                "range_x": rng & 0xF, "range_y": (rng >> 4) & 0xF, "unkonwn_param2": rom.read8(e + 11),
                "trainer": rom.read8(e + 12), "unkonwn_param3": rom.read8(e + 13), "view_radius": rom.read16(e + 14),
                "script_offset": rom.read_offset(e + 16), "person_id": rom.read16(e + 20),
                "unkonwn_param4": rom.read16(e + 22)})
        r["person_events"] = persons

        warps = []
        for i in range(num_warps if warp_offset >= 0 else 0):
            e = warp_offset + 8 * i
            warps.append({"x": rom.read16(e), "y": rom.read16(e + 2), "talking_level": rom.read8(e + 4),
                          "target_warp_no": rom.read8(e + 5), "target_map": rom.read8(e + 6),
                          "target_bank": rom.read8(e + 7)})
        r["warp_events"] = warps

        scripts = []
        for i in range(num_scripts if script_ev_offset >= 0 else 0):
            e = script_ev_offset + 0x10 * i
            scripts.append({"x": rom.read16(e), "y": rom.read16(e + 2), "talking_level": rom.read8(e + 4),
                            "unknown1": rom.read8(e + 5), "var_num": rom.read16(e + 6), "var_value": rom.read16(e + 8),
                            "unknown2": rom.read16(e + 10), "script_offset": rom.read_offset(e + 12)})
        r["script_events"] = scripts

        signs = []
        for i in range(num_signs if sign_offset >= 0 else 0):
            e = sign_offset + 0x0C * i
            st = rom.read8(e + 5)
            s = {"x": rom.read16(e), "y": rom.read16(e + 2), "talking_level": rom.read8(e + 4),
                 "signpost_type": st, "unknown": rom.read16(e + 6)}
            if 0 <= st <= 4:
                s["script_offset"] = rom.read_offset(e + 8)
            elif 5 <= st <= 7:
                s["item_id"] = rom.read16(e + 8)
                s["hidden_id"] = rom.read8(e + 10)
                s["amount"] = rom.read8(e + 11)
                if self.engine.engine == ENGINE_FRLG:
                    s["quantity"] = rom.read8(e + 11) & 0x7F
                    s["underfoot"] = (rom.read8(e + 11) & 0x80) != 0
                else:
                    s["hidden_id"] = rom.read16(e + 10)
                    s["quantity"] = 1
            elif st == 8:
                s["secret_base_id"] = rom.read32(e + 8)
            signs.append(s)
        r["signposts"] = signs

        conns = []
        num_conn = rom.read32(connection_offset) if connection_offset >= 0 else 0
        addr = rom.read_offset(connection_offset + 4)
        i = 0
        while i < num_conn and i < 16 and addr >= 0:
            conns.append({"direction": rom.read8(addr), "offset": rom.read32(addr + 4),
                          "bank": rom.read8(addr + 8), "map": rom.read8(addr + 9)})
            addr += 12
            i += 1
        r["map_connections"] = conns
        return r

    def export_encounters(self, rom, offset):
        result = []
        if offset < 0:
            return result
        types = ("land", "water", "rock_smash", "fishing")
        slot_count = (12, 5, 5, 10)
        for i in range(4096):
            e = offset + 20 * i
            if rom.read8(e) == 0xFF:
                break
            header = {"bank": rom.read8(e), "map": rom.read8(e + 1)}
            for t in range(4):
                info = rom.read_offset(e + 4 + 4 * t)
                if info < 0:
                    continue
                mons = rom.read_offset(info + 4)
                if mons < 0:
                    continue
                lst = [[rom.read8(mons + 4 * s), rom.read8(mons + 4 * s + 1), rom.read16(mons + 4 * s + 2)]
                       for s in range(slot_count[t])]
                header[types[t]] = {"rate": rom.read8(info), "mons": lst}
            result.append(header)
        return result

    def person_palettes(self, rom, palette_offset):
        pal_map = {}
        for _ in range(1024):
            cur = rom.read_offset(palette_offset)
            if cur < 0:
                break
            palette_offset += 4
            tag = rom.read16(palette_offset)
            palette_offset += 2
            if rom.read16(palette_offset) != 0:
                break
            palette_offset += 2
            if tag not in pal_map:
                pal_map[tag] = cur
        return pal_map

    def count_person_sprites(self, rom, sprite_offset):
        n = 0
        while n < 1024 and rom.read_offset(sprite_offset + 4 * n) >= 0:
            n += 1
        return n

    def person_sprite(self, rom, sprite_offset, palette_offset, index, scale=True):
        key = (palette_offset, rom.n)
        if key not in _person_palette_cache:
            _person_palette_cache[key] = self.person_palettes(rom, palette_offset)
        pal_map = _person_palette_cache[key]

        info = rom.read_offset(sprite_offset + 4 * index)
        if info < 0:
            return None
        tag = rom.read16(info + 2)
        width = rom.read16(info + 8)
        height = rom.read16(info + 10)
        images = rom.read_offset(info + 0x1C)
        if images < 0 or width <= 0 or height <= 0 or width > 128 or height > 128:
            return None
        if tag not in pal_map:
            return None
        pal = gba_palette(rom, pal_map[tag], False)
        frame_size = width * height // 2
        frames = []
        for f in range(9):
            data = rom.read_offset(images + 8 * f)
            if data < 0 or rom.read16(images + 8 * f + 4) != frame_size:
                break
            frames.append(gba_image(rom, pal, data, width, height, False))
        if not frames:
            return None

        final = Image(4 * width, 4 * height, pal)
        order = ((0, 3, 0, 4), (2, 7, 2, 8), (2, 7, 2, 8), (1, 5, 1, 6))
        for row in range(4):
            for col in range(4):
                f = order[row][col]
                img = frames[f] if f < len(frames) else frames[0]
                if row == 2:
                    img = img.mirrored_h()
                final.draw(img, col * width, row * height)
        return final.scaled2() if scale else final

    def export_map_person_sprites(self, rom, sprite_offset, palette_offset):
        count = self.count_person_sprites(rom, sprite_offset)
        for i in range(min(count, 1000)):
            img = self.person_sprite(rom, sprite_offset, palette_offset, i, True)
            if img is not None:
                img.save(self.path + "char%03d.png" % i)


# =====================================================================
# RPG Maker XP data files (Ruby Marshal 4.8), objects are dicts with "RXClass"
# =====================================================================

class Writer:
    def __init__(self, doc, file_location):
        self.buf = bytearray(b'\x04\x08')
        self.symbols = {}
        if isinstance(doc, (list, dict)):
            self.write_token(doc)
        write_file(file_location, bytes(self.buf))

    def byte(self, b):
        self.buf.append(b & 0xFF)

    def write_token(self, token):
        if isinstance(token, list):
            self.byte(0x5B)
            self.write_fixnum(len(token))
            for t in token:
                self.write_token(t)
        elif isinstance(token, dict):
            if "RXClass" not in token:
                return
            cls = token["RXClass"]
            if cls == "dictionary":
                self.byte(0x7B)
                self.write_fixnum(len(token) - 1)
                for key in sorted(token):
                    if key == "RXClass":
                        continue
                    try:
                        k = int(key)
                    except ValueError:
                        k = 0
                    self.write_integer(k)
                    self.write_token(token[key])
            elif cls == "Table":
                self.byte(ord('u'))
                self.write_symbol_or_link("Table")
                x, y, z = _json_int(token.get("x")), _json_int(token.get("y")), _json_int(token.get("z"))
                num = x * y * z
                self.write_fixnum(num * 2 + 20)
                for v in (_json_int(token.get("shitty_num")), x, y, z, num):
                    self.write_32_bit(v)
                values = token.get("values", [])
                out = bytearray(2 * max(num, 0))
                for i in range(min(num, len(values))):
                    v = _json_int(values[i])
                    out[2 * i] = v & 0xFF
                    out[2 * i + 1] = (v >> 8) & 0xFF
                self.buf += out
            elif cls in ("Color", "Tone"):
                self.byte(ord('u'))
                self.write_symbol_or_link(cls)
                self.write_fixnum(32)
                for k in ("r", "g", "b", "alpha_gray"):
                    v = token.get(k, 0)
                    self.buf += struct.pack('<d', float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else 0.0)
            elif cls == "symbol":
                self.write_symbol_or_link(str(token.get("symbol_value", "")))
            else:
                self.byte(0x6F)
                self.write_symbol_or_link(str(cls))
                self.write_fixnum(len(token) - 1)
                for key in sorted(token):
                    if key == "RXClass":
                        continue
                    self.write_symbol_or_link(key)
                    self.write_token(token[key])
        elif isinstance(token, bool):
            self.byte(ord('T') if token else ord('F'))
        elif isinstance(token, (int, float)):
            self.write_integer(_json_int(token))
        elif token is None:
            self.byte(0x30)
        elif isinstance(token, str):
            self.write_string(token)

    def write_32_bit(self, n):
        for s in (0, 8, 16, 24):
            self.byte((n >> s) & 0xFF)

    def write_symbol_or_link(self, s):
        if s in self.symbols:
            self.byte(ord(';'))
            self.write_fixnum(self.symbols[s])
        else:
            self.byte(ord(':'))
            self.write_fixnum(len(s.encode('utf-16-le')) // 2)
            self.buf += s.encode('utf-8')
            self.symbols[s] = len(self.symbols)

    def write_fixnum(self, n):
        if n == 0:
            self.byte(0)
        elif n > 0:
            if n < 123:
                self.byte(n + 5)
            elif (n >> 8) == 0:
                self.byte(1); self.byte(n)
            elif (n >> 16) == 0:
                self.byte(2); self.byte(n); self.byte(n >> 8)
            elif (n >> 24) == 0:
                self.byte(3); self.byte(n); self.byte(n >> 8); self.byte(n >> 16)
            else:
                self.byte(4); self.byte(n); self.byte(n >> 8); self.byte(n >> 16); self.byte(n >> 24)
        else:
            if n > -124:
                self.byte(n - 5)
            elif -256 <= n <= -124:
                self.byte(0xFF)
                self.byte(((-n - 1) & 0xFF) ^ 0xFF)
            else:
                self.byte(0xFE)
                offset = 0xFEFF - (-n - 257)
                self.byte(offset)
                self.byte(offset >> 8)

    def write_integer(self, n):
        self.byte(ord('i'))
        self.write_fixnum(n)

    def write_string(self, s):
        self.byte(ord('"'))
        b = s.encode('utf-8')
        self.write_fixnum(len(b))
        self.buf += b


def _json_int(v):
    """QJsonValue::toInt()"""
    if isinstance(v, bool) or v is None:
        return 0
    if isinstance(v, float):
        if v != int(v):
            return 0
        v = int(v)
    if isinstance(v, int) and -0x80000000 <= v <= 0x7FFFFFFF:
        return v
    return 0


class Factory:
    @staticmethod
    def audiofile(name="", volume=100, pitch=100):
        return {"@name": name, "@volume": volume, "@pitch": pitch, "RXClass": "RPG::AudioFile"}

    @staticmethod
    def empty_event_command():
        return {"@code": 0, "@indent": 0, "@parameters": [], "RXClass": "RPG::EventCommand"}

    @staticmethod
    def event_command(code, indent, parameters):
        return {"@code": code, "@indent": indent, "@parameters": parameters, "RXClass": "RPG::EventCommand"}

    @staticmethod
    def new_tileset(tid):
        obj = {"@autotile_names": [""] * 7, "@battleback_name": "", "@fog_blend_type": 0, "@fog_hue": 0,
               "@fog_name": "", "@fog_opacity": 64, "@fog_sx": 0, "@fog_sy": 0, "@fog_zoom": 200, "@id": tid,
               "@name": "", "@panorama_hue": 0, "@panorama_name": ""}
        table = {"RXClass": "Table", "shitty_num": 1, "values": [0] * 384, "x": 384, "y": 1, "z": 1}
        obj["@passages"] = table
        obj["@terrain_tags"] = dict(table)
        pr = dict(table)
        pr["values"] = [5] + [0] * 383
        obj["@priorities"] = pr
        obj["@tileset_name"] = ""
        obj["RXClass"] = "RPG::Tileset"
        return obj

    @staticmethod
    def new_map():
        return {"@autoplay_bgm": False, "@autoplay_bgs": False, "@bgm": Factory.audiofile("", 100, 100),
                "@bgs": Factory.audiofile("", 80, 100),
                "@data": {"RXClass": "Table", "shitty_num": 3, "values": [0] * 900, "x": 20, "y": 15, "z": 3},
                "@encounter_list": [], "@encounter_step": 30, "@events": {"RXClass": "dictionary"},
                "@height": 15, "@tileset_id": 1, "@width": 20, "RXClass": "RPG::Map"}

    @staticmethod
    def map_info(expanded, name, order, parent, scroll_x, scroll_y):
        return {"@expanded": expanded, "@name": name, "@order": order, "@parent_id": parent,
                "@scroll_x": scroll_x, "@scroll_y": scroll_y, "RXClass": "RPG::MapInfo"}

    @staticmethod
    def page_condition(self_switch_valid, switch1_valid, switch2_valid, variable_valid, self_switch_ch,
                       switch1_id, switch2_id, variable_id, variable_value):
        obj = {}
        if 0 <= self_switch_ch <= 3:
            obj["@self_switch_ch"] = "ABCD"[self_switch_ch]
        obj.update({"@self_switch_valid": self_switch_valid, "@switch1_id": switch1_id, "@switch1_valid": switch1_valid,
                    "@switch2_id": switch2_id, "@switch2_valid": switch2_valid, "@variable_id": variable_id,
                    "@variable_valid": variable_valid, "@variable_value": variable_value,
                    "RXClass": "RPG::Event::Page::Condition"})
        return obj

    @staticmethod
    def page_graphic(character_name, character_hue, blend_type, direction, opacity, pattern, tile_id):
        return {"@blend_type": blend_type, "@character_hue": character_hue, "@character_name": character_name,
                "@direction": direction, "@opacity": opacity, "@pattern": pattern, "@tile_id": tile_id,
                "RXClass": "RPG::Event::Page::Graphic"}

    @staticmethod
    def move_route(repeat, skippable):
        return {"@repeat": repeat, "@skippable": skippable,
                "@list": [{"@code": 0, "@parameters": [], "RXClass": "RPG::MoveCommand"}], "RXClass": "RPG::MoveRoute"}

    @staticmethod
    def move_command(code, parameters):
        return {"@code": code, "@parameters": parameters, "RXClass": "RPG::MoveCommand"}

    @staticmethod
    def color_tone(r, g, b, gray, tone):
        return {"r": r, "g": g, "b": b, "alpha_gray": gray, "RXClass": "Tone" if tone else "Color"}

    @staticmethod
    def event_page(always_on_top, direction_fix, step_anime, through, walk_anime, move_type, move_speed, move_freq,
                   trigger, condition, lst, graphic, move_route):
        return {"@always_on_top": always_on_top, "@condition": condition, "@direction_fix": direction_fix,
                "@step_anime": step_anime, "@through": through, "@walk_anime": walk_anime, "@graphic": graphic,
                "@list": lst, "@move_route": move_route, "@move_type": move_type, "@move_speed": move_speed,
                "@move_frequency": move_freq, "@trigger": trigger, "RXClass": "RPG::Event::Page"}

    @staticmethod
    def event(eid, x, y):
        page = Factory.event_page(False, False, False, False, True, 0, 3, 3, 0,
                                  Factory.page_condition(False, False, False, False, 0, 1, 1, 1, 0),
                                  [Factory.empty_event_command()],
                                  Factory.page_graphic("", 0, 0, 2, 255, 0, 0),
                                  Factory.move_route(True, False))
        return {"@id": eid, "@x": x, "@y": y, "@name": "Event %d" % eid, "@pages": [page], "RXClass": "RPG::Event"}


# =====================================================================
# ScriptExtractor (event scripts -> RPG Maker event commands)
# =====================================================================

BASE_COMMANDS = [
    (0x00, "nop", ""), (0x01, "nop1", ""), (0x02, "end", ""), (0x03, "return", ""), (0x04, "call", "p"),
    (0x05, "goto", "p"), (0x06, "goto_if", "cp"), (0x07, "call_if", "cp"), (0x08, "gotostd", "b"),
    (0x09, "callstd", "b"), (0x0A, "gotostd_if", "cb"), (0x0B, "callstd_if", "cb"), (0x0C, "returnram", ""),
    (0x0D, "endram", ""), (0x0E, "setmysteryeventstatus", "b"), (0x0F, "loadword", "bw"), (0x10, "loadbyte", "bb"),
    (0x11, "setptr", "bw"), (0x12, "loadbytefromptr", "bw"), (0x13, "setptrbyte", "bw"), (0x14, "copylocal", "bb"),
    (0x15, "copybyte", "ww"), (0x16, "setvar", "hh"), (0x17, "addvar", "hh"), (0x18, "subvar", "hh"),
    (0x19, "copyvar", "hh"), (0x1A, "setorcopyvar", "hh"), (0x1B, "compare_local_to_local", "bb"),
    (0x1C, "compare_local_to_value", "bb"), (0x1D, "compare_local_to_ptr", "bw"), (0x1E, "compare_ptr_to_local", "wb"),
    (0x1F, "compare_ptr_to_value", "wb"), (0x20, "compare_ptr_to_ptr", "ww"), (0x21, "compare_var_to_value", "hh"),
    (0x22, "compare_var_to_var", "hh"), (0x23, "callnative", "w"), (0x24, "gotonative", "w"), (0x25, "special", "h"),
    (0x26, "specialvar", "hh"), (0x27, "waitstate", ""), (0x28, "delay", "h"), (0x29, "setflag", "h"),
    (0x2A, "clearflag", "h"), (0x2B, "checkflag", "h"), (0x2C, "initclock", "hh"), (0x2D, "dotimebasedevents", ""),
    (0x2E, "gettime", ""), (0x2F, "playse", "h"), (0x30, "waitse", ""), (0x31, "playfanfare", "h"),
    (0x32, "waitfanfare", ""), (0x33, "playbgm", "hb"), (0x34, "savebgm", "h"), (0x35, "fadedefaultbgm", ""),
    (0x36, "fadenewbgm", "h"), (0x37, "fadeoutbgm", "b"), (0x38, "fadeinbgm", "b"), (0x39, "warp", "W"),
    (0x3A, "warpsilent", "W"), (0x3B, "warpdoor", "W"), (0x3C, "warphole", "M"), (0x3D, "warpteleport", "W"),
    (0x3E, "setwarp", "W"), (0x3F, "setdynamicwarp", "W"), (0x40, "setdivewarp", "W"), (0x41, "setholewarp", "W"),
    (0x42, "getplayerxy", "hh"), (0x43, "getpartysize", ""), (0x44, "additem", "hh"), (0x45, "removeitem", "hh"),
    (0x46, "checkitemspace", "hh"), (0x47, "checkitem", "hh"), (0x48, "checkitemtype", "h"), (0x49, "addpcitem", "hh"),
    (0x4A, "checkpcitem", "hh"), (0x4B, "adddecoration", "h"), (0x4C, "removedecoration", "h"),
    (0x4D, "checkdecor", "h"), (0x4E, "checkdecorspace", "h"), (0x4F, "applymovement", "hm"),
    (0x50, "applymovementat", "hmM"), (0x51, "waitmovement", "h"), (0x52, "waitmovementat", "hM"),
    (0x53, "removeobject", "h"), (0x54, "removeobjectat", "hM"), (0x55, "addobject", "h"), (0x56, "addobjectat", "hM"),
    (0x57, "setobjectxy", "hhh"), (0x58, "showobjectat", "hM"), (0x59, "hideobjectat", "hM"), (0x5A, "faceplayer", ""),
    (0x5B, "turnobject", "hb"), (0x5C, "trainerbattle", "*"), (0x5D, "dotrainerbattle", ""),
    (0x5E, "gotopostbattlescript", ""), (0x5F, "gotobeatenscript", ""), (0x60, "checktrainerflag", "h"),
    (0x61, "settrainerflag", "h"), (0x62, "cleartrainerflag", "h"), (0x63, "setobjectxyperm", "hhh"),
    (0x64, "copyobjectxytoperm", "h"), (0x65, "setobjectmovementtype", "hb"), (0x66, "waitmessage", ""),
    (0x67, "message", "t"), (0x68, "closemessage", ""), (0x69, "lockall", ""), (0x6A, "lock", ""),
    (0x6B, "releaseall", ""), (0x6C, "release", ""), (0x6D, "waitbuttonpress", ""), (0x6E, "yesnobox", "bb"),
    (0x6F, "multichoice", "bbbb"), (0x70, "multichoicedefault", "bbbbb"), (0x71, "multichoicegrid", "bbbbb"),
    (0x72, "drawbox", ""), (0x73, "erasebox", "bbbb"), (0x74, "drawboxtext", "bbbb"), (0x75, "showmonpic", "hbb"),
    (0x76, "hidemonpic", ""), (0x77, "showcontestpainting", "b"), (0x78, "braillemessage", "t"),
    (0x79, "givemon", "hbhwwb"), (0x7A, "giveegg", "h"), (0x7B, "setmonmove", "bbh"), (0x7C, "checkpartymove", "h"),
    (0x7D, "bufferspeciesname", "sh"), (0x7E, "bufferleadmonspeciesname", "s"), (0x7F, "bufferpartymonnick", "sh"),
    (0x80, "bufferitemname", "sh"), (0x81, "bufferdecorationname", "sh"), (0x82, "buffermovename", "sh"),
    (0x83, "buffernumberstring", "sh"), (0x84, "bufferstdstring", "sh"), (0x85, "bufferstring", "st"),
    (0x86, "pokemart", "P"), (0x87, "pokemartdecoration", "P"), (0x88, "pokemartdecoration2", "P"),
    (0x89, "playslotmachine", "h"), (0x8A, "setberrytree", "bbb"), (0x8B, "choosecontestmon", ""),
    (0x8C, "startcontest", ""), (0x8D, "showcontestresults", ""), (0x8E, "contestlinktransfer", ""),
    (0x8F, "random", "h"), (0x90, "addmoney", "wb"), (0x91, "removemoney", "wb"), (0x92, "checkmoney", "wb"),
    (0x93, "showmoneybox", "bbb"), (0x94, "hidemoneybox", "bb"), (0x95, "updatemoneybox", "bbb"),
    (0x96, "getpokenewsactive", "h"), (0x97, "fadescreen", "b"), (0x98, "fadescreenspeed", "bb"),
    (0x99, "setflashlevel", "h"), (0x9A, "animateflash", "b"), (0x9B, "messageautoscroll", "t"),
    (0x9C, "dofieldeffect", "h"), (0x9D, "setfieldeffectargument", "bh"), (0x9E, "waitfieldeffect", "h"),
    (0x9F, "setrespawn", "h"), (0xA0, "checkplayergender", ""), (0xA1, "playmoncry", "hh"),
    (0xA2, "setmetatile", "hhhh"), (0xA3, "resetweather", ""), (0xA4, "setweather", "h"), (0xA5, "doweather", ""),
    (0xA6, "setstepcallback", "b"), (0xA7, "setmaplayoutindex", "h"), (0xA8, "setobjectsubpriority", "hMb"),
    (0xA9, "resetobjectsubpriority", "hM"), (0xAA, "createvobject", "bbhhbb"), (0xAB, "turnvobject", "bb"),
    (0xAC, "opendoor", "hh"), (0xAD, "closedoor", "hh"), (0xAE, "waitdooranim", ""), (0xAF, "setdooropen", "hh"),
    (0xB0, "setdoorclosed", "hh"), (0xB1, "addelevmenuitem", "bhhh"), (0xB2, "showelevmenu", ""),
    (0xB3, "checkcoins", "h"), (0xB4, "addcoins", "h"), (0xB5, "removecoins", "h"), (0xB6, "setwildbattle", "hbh"),
    (0xB7, "dowildbattle", ""), (0xB8, "setvaddress", "w"), (0xB9, "vgoto", "w"), (0xBA, "vcall", "w"),
    (0xBB, "vgoto_if", "cw"), (0xBC, "vcall_if", "cw"), (0xBD, "vmessage", "w"), (0xBE, "vbuffermessage", "w"),
    (0xBF, "vbufferstring", "sw"), (0xC0, "showcoinsbox", "bb"), (0xC1, "hidecoinsbox", "bb"),
    (0xC2, "updatecoinsbox", "bb"), (0xC3, "incrementgamestat", "b"), (0xC4, "setescapewarp", "W"),
    (0xC5, "waitmoncry", ""), (0xC6, "bufferboxname", "sh"), (0xC7, "textcolor", "b"), (0xC8, "loadhelp", "t"),
    (0xC9, "unloadhelp", ""), (0xCA, "signmsg", ""), (0xCB, "normalmsg", ""), (0xCC, "comparestat", "bw"),
    (0xCD, "setmonmodernfatefulencounter", "h"), (0xCE, "checkmonmodernfatefulencounter", "h"),
    (0xCF, "trywondercardscript", ""), (0xD0, "setworldmapflag", "h"), (0xD1, "warpspinenter", "W"),
    (0xD2, "setmonmetlocation", "hb"), (0xD3, "getbraillestringwidth", "t"), (0xD4, "bufferitemnameplural", "shh"),
]

EMERALD_COMMANDS = [
    (0xD3, "moverotatingtileobjects", "h"), (0xD4, "turnrotatingtileobjects", ""), (0xD5, "initrotatingtilepuzzle", "h"),
    (0xD6, "freerotatingtilepuzzle", ""), (0xD7, "warpmossdeepgym", "W"), (0xD8, "selectapproachingtrainer", ""),
    (0xD9, "lockfortrainer", ""), (0xDA, "closebraillemessage", ""), (0xDB, "messageinstant", "t"),
    (0xDC, "fadescreenswapbuffers", "b"), (0xDD, "buffertrainerclassname", "sh"), (0xDE, "buffertrainername", "sh"),
    (0xDF, "pokenavcall", "t"), (0xE0, "warpwhitefade", "W"), (0xE1, "buffercontestname", "sh"),
    (0xE2, "bufferitemnameplural", "shh"),
]


def h2(v):
    return "0x%02x" % (v & 0xFF)


def h4(v):
    return "0x%04x" % (v & 0xFFFF)


def h8(v):
    return "0x%08x" % (v & 0xFFFFFFFF)


MAX_COMMANDS = 4000
MAX_DEPTH = 24
_TRAINER_TYPE_NAMES = ["single", "continue_script_no_music", "continue_script", "single_no_intro_text", "double",
                       "rematch", "continue_script_double", "rematch_double", "continue_script_double_no_music",
                       "earlyrival"]
_TRAINER_TYPE_NAMES_RSE = _TRAINER_TYPE_NAMES[:9] + ["pyramid", "set_trainer_a", "set_trainer_b", "hill"]
_COND_OPS = ["<", "==", ">", "<=", ">=", "!="]

# RPG Maker ids of the GBA flags and variables (see README)
SWITCH_BASE = 1000            # flag f (< 0x1000) -> switch 1000 + f
VARIABLE_BASE = 1000          # var 0x4000 + k -> variable 1000 + k
SPECIAL_VARIABLE_BASE = 1300  # var 0x8000 + k -> variable 1300 + k (VAR_RESULT 0x800D -> 1313)
STR_VARIABLE_BASE = 1400      # STR_VAR_1..3 -> variables 1400..1402 (shown with \v[1400] in texts)
TRAINER_FLAGS_START = 0x500
VAR_RESULT = 0x800D
VAR_LAST_TALKED = 0x800F

# convert() results
R_END, R_RETURN, R_JUMP, R_STOP = 0, 1, 2, 3

# GBA comparison (0 <, 1 ==, 2 >, 3 <=, 4 >=, 5 !=) -> RPG Maker variable operator (0 ==, 1 >=, 2 <=, 3 >, 4 <, 5 !=)
_RM_OPS = [4, 0, 3, 2, 1, 5]
# movement directions (0 down, 1 up, 2 left, 3 right) -> RPG Maker move / turn commands and jump offsets
_RM_MOVE = [1, 4, 2, 3]
_RM_TURN = [16, 19, 17, 18]
_DX = [0, 0, -1, 1]
_DY = [1, -1, 0, 0]
# diagonal directions (up left, up right, down left, down right) -> RPG Maker move commands
_RM_DIAGONAL = [7, 8, 5, 6]
# GBA directions (1 south, 2 north, 3 west, 4 east) -> movement direction
_GBA_DIR = {1: 0, 2: 1, 3: 2, 4: 3}

# movement actions (pokefirered / pokeemerald include/constants/event_object_movement.h):
# (first, last, kind), directional kinds are ordered down, up, left, right
_MOVEMENTS_FRLG = [
    (0x00, 0x07, "face"), (0x08, 0x13, "walk"), (0x14, 0x17, "jump2"), (0x18, 0x1C, "delay"), (0x1D, 0x20, "walk"),
    (0x21, 0x30, "face"), (0x31, 0x44, "walk"), (0x46, 0x49, "jump2"), (0x4A, 0x4A, "face_player"),
    (0x4B, 0x4B, "face_away"), (0x4C, 0x4C, "lock"), (0x4D, 0x4D, "unlock"), (0x4E, 0x51, "jump"),
    (0x52, 0x55, "jump0"), (0x60, 0x60, "invisible"), (0x61, 0x61, "visible"), (0x62, 0x62, "exclaim"),
    (0x9B, 0x9E, "walk"), (0xA0, 0xA3, "walk"), (0xA6, 0xA9, "jump2"), (0xFE, 0xFF, "end"),
]
_MOVEMENTS_RSE = [
    (0x00, 0x03, "face"), (0x04, 0x0B, "walk"), (0x0C, 0x0F, "jump2"), (0x10, 0x14, "delay"), (0x15, 0x18, "walk"),
    (0x19, 0x28, "face"), (0x29, 0x38, "walk"), (0x3A, 0x3D, "jump2"), (0x3E, 0x3E, "face_player"),
    (0x3F, 0x3F, "face_away"), (0x40, 0x40, "lock"), (0x41, 0x41, "unlock"), (0x42, 0x45, "jump"),
    (0x46, 0x49, "jump0"), (0x54, 0x54, "invisible"), (0x55, 0x55, "visible"), (0x56, 0x56, "exclaim"),
    (0x8C, 0x93, "diagonal"), (0xFE, 0xFF, "end"),
]
_DELAY_FRAMES = [1, 2, 4, 8, 16]

# GBA weather -> Essentials weather id number (-1: not possible)
_WEATHER = [0, 0, 0, 1, 3, 2, 8, -1, 5, 8, -1, 0, 7, 6, -1]


def flag_switch(flag):
    return SWITCH_BASE + flag if 0 <= flag < 0x1000 else 0


def var_variable(var):
    if 0x4000 <= var <= 0x40FF:
        return VARIABLE_BASE + var - 0x4000
    if 0x8000 <= var <= 0x80FF:
        return SPECIAL_VARIABLE_BASE + var - 0x8000
    return 0


def ruby_string(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'


def frames_to_wait(frames):
    """GBA frames (60 per second) -> Essentials wait units (20 per second)"""
    return max(1, (frames + 2) // 3)


class ScriptContext:
    """data of the project and the current map used by the script conversion"""

    def __init__(self):
        self.item_names = []      # item id -> Essentials ID
        self.species_names = []
        self.move_names = []
        self.trainers = []        # trainer id -> (trainer type, name, version) or None
        self.maps = {}            # (group, num) -> RPG Maker map id
        self.warps = {}           # (group, num) -> [(x, y), ...]
        self.audio = {}           # song id -> (folder, file name)
        self.map_key = (-1, -1)   # current map
        self.objects = {}         # local id -> (event id, flag)
        self.lose_texts = {}      # trainer id -> text of the first trainerbattle (collected)


class ScriptExtractor:
    """
    Converts a GBA event script into an RPG Maker XP event command list.

    The command layout is taken from the decompilation projects (asm/macros/event.inc). Commands that have an
    RPG Maker XP / Essentials equivalent are converted (messages, flags -> switches, vars -> variables,
    conditions -> conditional branches, movements -> move routes, warps, items, Pokemon, trainer and wild
    battles, marts, audio, weather, ...), everything else becomes a comment. "goto" loops and jumps to already
    converted code become labels.
    """

    def __init__(self, engine=None, context=None):
        if engine is None:
            engine = EngineInfo(ENGINE_FRLG)
        self.engine = engine
        self.context = context if context is not None else ScriptContext()
        self.commands = {c[0]: c for c in BASE_COMMANDS}
        if engine.engine == ENGINE_RSE:
            for c in EMERALD_COMMANDS:
                self.commands[c[0]] = c
        self.movements = _MOVEMENTS_RSE if engine.engine == ENGINE_RSE else _MOVEMENTS_FRLG
        self.list = []
        self.call_stack = set()
        self.visited = set()          # (call context, offset)
        self.call_indent = {}
        self.used_return_labels = set()
        self.ctx = 0
        self.ctx_count = 0
        self.map_id = 0
        self.event_id = 0
        self.command_count = 0
        self.last_compare = ("none",)
        self.special_vars = {}
        self.wild_battle = None
        self.trainer_switch = 0       # switch of the first trainer battle

    # ---------------- output helpers ----------------

    def cmd(self, code, indent, params):
        self.list.append(Factory.event_command(code, indent, params))

    def add_comment(self, indent, text):
        self.cmd(108, indent, [text])

    def add_script(self, indent, text):
        self.cmd(355, indent, [text])

    def set_result(self, indent, expression, var=VAR_RESULT):
        self.add_script(indent, "pbSet(%d, %s)" % (var_variable(var), expression))

    def add_message(self, rom, indent, text_offset):
        # every paragraph becomes one "Show Text" (101) with continuation lines (401)
        paragraphs = rom.read_message(text_offset)
        if not paragraphs:
            self.cmd(101, indent, [""])
            return
        for lines in paragraphs:
            for i, line in enumerate(lines):
                for k in range(3):
                    line = line.replace("[STR_VAR_%d]" % (k + 1), "\\v[%d]" % (STR_VARIABLE_BASE + k))
                # RPG Maker shows max. 4 lines per message
                self.cmd(101 if i % 4 == 0 else 401, indent, [line])

    def message_text(self, rom, text_offset):
        return " ".join(" ".join(lines) for lines in rom.read_message(text_offset))

    def add_choices(self, indent, var):
        """Yes / No choice that sets var to 1 (yes) or 0 (no)"""
        v = var_variable(var)
        self.cmd(102, indent, [["Yes", "No"], 2])
        for i, text in enumerate(("Yes", "No")):
            self.cmd(402, indent, [i, text])
            self.cmd(122, indent + 1, [v, v, 0, 0, 1 - i])
            self.cmd(0, indent + 1, [])
        self.cmd(404, indent, [])

    def add_switch(self, indent, flag, on):
        s = flag_switch(flag)
        if s:
            self.cmd(121, indent, [s, s, 0 if on else 1])
        return s != 0

    def symbol(self, names, index):
        if 0 < index < len(names) and names[index] != '':
            return ":" + names[index]
        return None

    def item(self, item):
        return self.symbol(self.context.item_names, item)

    def species(self, species):
        return self.symbol(self.context.species_names, species)

    def move(self, move):
        return self.symbol(self.context.move_names, move)

    def value_expression(self, value):
        """script expression of a "var or value" argument"""
        v = var_variable(value)
        return "$game_variables[%d]" % v if v else str(value)

    def event_flag(self):
        """flag of the converted person event (0: none)"""
        for event_id, flag in self.context.objects.values():
            if event_id == self.event_id:
                return flag
        return 0

    def is_std_item_parameter(self, rom, offset):
        """True if the setorcopyvar commands at offset are followed by a callstd that uses them
        (giveitem, finditem, givedecoration, FRLG: putitemaway, msgreceiveditem, RSE: register_matchcall)"""
        while rom.read8(offset) == 0x1A:
            offset += 5
        std = rom.read8(offset + 1)
        return rom.read8(offset) == 0x09 and (std in (0, 1, 7, 8) or (std == 9 and self.engine.engine != ENGINE_RSE))

    def character(self, local_id):
        """RPG Maker character id of a GBA object (-1 player, 0 this event, None unknown)"""
        if local_id == 0xFF:
            return -1
        if local_id == VAR_LAST_TALKED:
            return 0
        obj = self.context.objects.get(local_id)
        return obj[0] if obj else None

    def character_expression(self, local_id):
        c = self.character(local_id)
        if c is None:
            return None
        if c == 0:
            return "get_character(0)"
        return "$game_player" if c < 0 else "$game_map.events[%d]" % c

    # ---------------- conditions ----------------

    def condition_text(self, condition):
        op = _COND_OPS[condition] if 0 <= condition < 6 else "cond_%d" % condition
        k = self.last_compare
        if k[0] == "flag":
            if condition in (1, 4):
                return "flag %s is set" % h4(k[1])
            if condition in (0, 5):
                return "flag %s is not set" % h4(k[1])
            return "flag %s %s" % (h4(k[1]), op)
        if k[0] == "var_value":
            return "var %s %s %s" % (h4(k[1]), op, h4(k[2]))
        if k[0] == "var_var":
            return "var %s %s var %s" % (h4(k[1]), op, h4(k[2]))
        if k[0] == "other":
            return "%s %s" % (k[1], op)
        return "result " + op

    def branch_parameters(self, condition, description):
        """parameters of the conditional branch (111) for goto_if / call_if"""
        k = self.last_compare
        if 0 <= condition < 6:
            if k[0] == "flag":
                s = flag_switch(k[1])
                if s and condition in (1, 4):
                    return [0, s, 0]
                if s and condition in (0, 5):
                    return [0, s, 1]
            elif k[0] == "var_value":
                v = var_variable(k[1])
                if v:
                    return [1, v, 0, k[2], _RM_OPS[condition]]
            elif k[0] == "var_var":
                v1, v2 = var_variable(k[1]), var_variable(k[2])
                if v1 and v2:
                    return [1, v1, 1, v2, _RM_OPS[condition]]
                if v1:
                    return [1, v1, 0, k[2], _RM_OPS[condition]]
        return [12, "false # %s if %s" % (description, self.condition_text(condition))]

    # ---------------- labels ----------------

    def label(self, offset):
        name = h8(offset + 0x08000000)
        return name if self.ctx == 0 else "%s/%d" % (name, self.ctx)

    def enter(self, offset, indent):
        """marks the script position as converted (label), returns False and adds a jump if it was converted before"""
        key = (self.ctx, offset)
        if key in self.visited:
            self.cmd(119, indent, [self.label(offset)])
            return False
        self.visited.add(key)
        self.cmd(118, indent, [self.label(offset)])
        return True

    def remove_unused_labels(self):
        used = set(c["@parameters"][0] for c in self.list if c["@code"] == 119)
        self.list = [c for c in self.list if c["@code"] != 118 or c["@parameters"][0] in used]

    # ---------------- conversion ----------------

    def convert_script_to_rpgmaker_event_list(self, rom, offset, map_id, event_id):
        self.list = []
        self.map_id = map_id
        self.event_id = event_id
        self.command_count = 0
        self.call_stack = set()
        self.visited = set()
        self.ctx = 0
        if offset <= 0:
            self.add_comment(0, "empty script offset given")
        else:
            self.convert(rom, offset, 0, 0)
        self.remove_unused_labels()
        self.list.append(Factory.empty_event_command())
        return self.list

    def end_script(self, indent):
        if indent > 0 or self.ctx != 0:
            self.cmd(115, indent, [])  # exit event processing
        return R_END

    def call(self, rom, target, indent, depth):
        """inlines the script at target like a "call", returns the result of the called script"""
        if target < 0 or target in self.call_stack:
            self.add_comment(indent, "recursive call %s -- skipped" % h8(target + 0x08000000))
            return R_RETURN
        saved = self.ctx
        self.ctx_count += 1
        c = self.ctx_count
        self.ctx = c
        self.call_indent[c] = indent
        self.call_stack.add(target)
        r = self.convert(rom, target, indent, depth + 1)
        self.call_stack.discard(target)
        self.ctx = saved
        if c in self.used_return_labels:
            self.cmd(118, indent, ["return/%d" % c])
            return R_RETURN
        return r

    def std_script(self, rom, std, indent):
        """callstd / gotostd"""
        rse = self.engine.engine == ENGINE_RSE
        if std in (0, 1):  # STD_OBTAIN_ITEM (giveitem), STD_FIND_ITEM (finditem)
            item = self.special_vars.get(0x8000, 0)
            amount = self.special_vars.get(0x8001, 1)
            s = self.item(item)
            if s is None:
                self.add_comment(indent, "%s item %s amount %s" % ("finditem" if std == 1 else "giveitem",
                                                                   h4(item), h4(amount)))
                return
            function = "pbItemBall" if std == 1 else "pbReceiveItem"
            call = "%s(%s, %d)" % (function, s, amount) if amount > 1 else "%s(%s)" % (function, s)
            flag = self.event_flag()
            if std == 1 and flag_switch(flag):
                # item ball: hidden after it was picked up
                self.cmd(111, indent, [12, call])
                self.add_switch(indent + 1, flag, True)
                self.cmd(0, indent + 1, [])
                self.cmd(412, indent, [])
            else:
                self.set_result(indent, call + " ? 1 : 0")
        elif std in (2, 3, 4, 6):  # MSGBOX_NPC, MSGBOX_SIGN, MSGBOX_DEFAULT, MSGBOX_AUTOCLOSE
            pass
        elif std == 5:  # MSGBOX_YESNO
            self.add_choices(indent, VAR_RESULT)
        elif std == 7:
            self.add_comment(indent, "givedecoration %s" % h4(self.special_vars.get(0x8000, 0)))
        elif std == 9 and not rse:  # STD_RECEIVED_ITEM: the item was added before (additem)
            pass
        elif std in (9, 10) and rse:  # MSGBOX_GETPOINTS, MSGBOX_POKENAV
            pass
        elif std == 8 and rse:
            self.add_comment(indent, "register_matchcall %s" % h4(self.special_vars.get(0x8000, 0)))
        else:
            self.add_comment(indent, "callstd %d" % std)

    def warp(self, group, num, warp, x, y, fade):
        key = (group, num)
        if key not in self.context.maps:
            return None
        warps = self.context.warps.get(key, [])
        if warp != 0xFF and 0 <= warp < len(warps):
            x, y = warps[warp]
        if x < 0 or y < 0:
            return None
        return [0, self.context.maps[key], x, y, 0, 0 if fade else 1]

    def add_move_route(self, rom, indent, local_id, movement, description):
        c = self.character(local_id)
        if c is None or movement < 0:
            self.add_comment(indent, description)
            return
        route = Factory.move_route(False, False)
        commands = []
        pos = movement
        while pos < rom.n and len(commands) < 256:
            b = rom.read8(pos)
            pos += 1
            kind, d = None, 0
            for first, last, k in self.movements:
                if first <= b <= last:
                    kind, d = k, (b - first) % 4
                    if k == "delay":
                        d = b - first
                    break
            if kind == "end":
                break
            if kind == "face":
                commands.append(Factory.move_command(_RM_TURN[d], []))
            elif kind == "walk":
                commands.append(Factory.move_command(_RM_MOVE[d], []))
            elif kind == "diagonal":
                commands.append(Factory.move_command(_RM_DIAGONAL[d], []))
            elif kind in ("jump", "jump2"):
                n = 2 if kind == "jump2" else 1
                commands.append(Factory.move_command(14, [_DX[d] * n, _DY[d] * n]))
            elif kind == "jump0":
                commands.append(Factory.move_command(_RM_TURN[d], []))
                commands.append(Factory.move_command(14, [0, 0]))
            elif kind == "delay":
                commands.append(Factory.move_command(15, [frames_to_wait(_DELAY_FRAMES[d])]))
            elif kind == "face_player":
                commands.append(Factory.move_command(25, []))
            elif kind == "face_away":
                commands.append(Factory.move_command(26, []))
            elif kind == "lock":
                commands.append(Factory.move_command(35, []))
            elif kind == "unlock":
                commands.append(Factory.move_command(36, []))
            elif kind == "invisible":
                commands.append(Factory.move_command(42, [0]))
            elif kind == "visible":
                commands.append(Factory.move_command(42, [255]))
            elif kind == "exclaim":
                commands.append(Factory.move_command(45, ["pbExclaim(self)"]))
            else:
                commands.append(Factory.move_command(45, ["# movement action %s" % h2(b)]))
        route["@list"] = commands + route["@list"]
        self.cmd(209, indent, [c, route])
        for m in commands:
            self.cmd(509, indent, [m])

    def add_turn(self, indent, character, turn_code):
        route = Factory.move_route(False, False)
        m = Factory.move_command(turn_code, [])
        route["@list"].insert(0, m)
        self.cmd(209, indent, [character, route])
        self.cmd(509, indent, [m])

    def add_audio(self, indent, song, kind, description):
        """kind: bgm, se, me"""
        folder, name = self.context.audio.get(song, ("", ""))
        if folder == "BGM" and kind == "bgm":
            self.cmd(241, indent, [Factory.audiofile(name, 100, 100)])
        elif folder == "SE" and kind != "bgm":
            self.cmd(250, indent, [Factory.audiofile(name, 100, 100)])
        elif folder == "BGM":
            self.add_script(indent, 'Audio.%s_play("Audio/BGM/%s", 100, 100)' % (kind, name))
        else:
            self.add_comment(indent, description)

    def add_fade(self, indent, mode):
        # FADE_FROM_BLACK 0, FADE_TO_BLACK 1, FADE_FROM_WHITE 2, FADE_TO_WHITE 3
        v = [0, -255, 0, 255][mode] if 0 <= mode <= 3 else 0
        self.cmd(223, indent, [Factory.color_tone(v, v, v, 0, True), 6])
        self.cmd(106, indent, [6])

    def trainer_battle(self, rom, offset, indent, depth):
        typ = rom.read8(offset)
        trainer = rom.read16(offset + 1)
        local_id = rom.read16(offset + 3)
        offset += 5
        if typ in (1, 2):
            layout = "ttp"
        elif typ == 3:
            layout = "t"
        elif typ in (4, 7):
            layout = "ttt"
        elif typ in (6, 8):
            layout = "tttp"
        else:
            layout = "tt"
        ptrs = []
        for _ in layout:
            ptrs.append(rom.read_offset(offset))
            offset += 4
        names = _TRAINER_TYPE_NAMES_RSE if self.engine.engine == ENGINE_RSE else _TRAINER_TYPE_NAMES
        tname = names[typ] if 0 <= typ < len(names) else "type_%d" % typ
        text = "trainerbattle_%s %s %s" % (tname, h4(trainer), h4(local_id))
        for p in ptrs:
            text += " " + h8(p + 0x08000000)
        if typ > 9 or (typ == 9 and self.engine.engine == ENGINE_RSE):  # Battle Pyramid / Trainer Hill
            self.add_comment(indent, text)
            return offset

        trainers = self.context.trainers
        t = trainers[trainer] if 0 <= trainer < len(trainers) else None
        flag = TRAINER_FLAGS_START + trainer
        switch = flag_switch(flag)
        check = typ not in (5, 7, 9) and switch != 0
        if switch and not self.trainer_switch and typ not in (5, 7, 9):
            self.trainer_switch = switch
        b = indent
        if check:
            self.cmd(111, indent, [0, switch, 1])  # not defeated yet
            b = indent + 1
        double = typ in (4, 6, 7, 8)
        if typ not in (3, 9):
            if t is not None:
                self.add_script(b, "pbTrainerIntro(:%s)" % t[0])
            self.add_message(rom, b, ptrs[0])
        lose = ptrs[0] if typ in (3, 9) else ptrs[1]
        lose_text = self.message_text(rom, lose)
        self.add_comment(b, "LoseText = " + lose_text)
        if t is not None and trainer not in self.context.lose_texts:
            self.context.lose_texts[trainer] = lose_text
        if typ == 9:
            self.add_comment(b, "Victory text: " + self.message_text(rom, ptrs[1]))
        if double:
            self.add_comment(b, "Not enough Pokemon text: " + self.message_text(rom, ptrs[2]))
            self.add_script(b, 'setBattleRule("double")')
        if t is None:
            self.add_comment(b, text + " -- trainer not found")
        else:
            battle = "TrainerBattle.start(:%s, %s%s)" % (t[0], ruby_string(t[1]), ", %d" % t[2] if t[2] > 0 else "")
            self.cmd(111, b, [12, battle])
            if switch:
                self.cmd(121, b + 1, [switch, switch, 0])
            if layout.endswith('p') and ptrs[-1] > 0:
                self.convert(rom, ptrs[-1], b + 1, depth + 1)
            self.cmd(0, b + 1, [])
            self.cmd(412, b, [])
            if typ not in (3, 9) and not (layout.endswith('p') and ptrs[-1] > 0):
                self.add_script(b, "pbTrainerEnd")
        if check:
            self.cmd(115, b, [])
            self.cmd(0, b, [])
            self.cmd(412, indent, [])
        return offset

    def convert(self, rom, offset, indent, depth):
        """converts the script at offset, returns R_END, R_RETURN, R_JUMP (to a label) or R_STOP"""
        if depth > MAX_DEPTH:
            self.add_comment(indent, "script nesting too deep -- stopping here")
            return R_STOP
        if not self.enter(offset, indent):
            return R_JUMP
        engine = self.engine.engine
        while True:
            self.command_count += 1
            if self.command_count > MAX_COMMANDS:
                self.add_comment(indent, "script too long -- stopping here")
                return R_STOP
            command_offset = offset
            opcode = rom.read8(offset)
            offset += 1
            cmd = self.commands.get(opcode)
            if cmd is None or offset >= rom.n:
                text = "unexpected end with byte " + h2(opcode) + " at " + h8(command_offset + 0x08000000)
                qdebug('"%s"' % text, "map id: ", str(self.map_id), "event id: ", str(self.event_id))
                self.add_comment(indent, text)
                return R_STOP
            _, name, args = cmd

            if args == "*":  # trainerbattle
                offset = self.trainer_battle(rom, offset, indent, depth)
                continue

            values = []
            text_args = []
            for a in args:
                if a in 'bcs':
                    v = rom.read8(offset)
                    offset += 1
                    values.append(v)
                    text_args.append("STR_VAR_%d" % (v + 1) if a == 's' else h2(v))
                elif a == 'h':
                    v = rom.read16(offset)
                    offset += 2
                    values.append(v)
                    text_args.append(h4(v))
                elif a == 'w':
                    v = rom.read32(offset)
                    offset += 4
                    values.append(v)
                    text_args.append(h8(v))
                elif a in 'ptmP':
                    v = rom.read_offset(offset)
                    values.append(v)
                    text_args.append(h8(v + 0x08000000) if v >= 0 else h8(rom.read32(offset)))
                    offset += 4
                elif a == 'M':
                    group, num = rom.read8(offset), rom.read8(offset + 1)
                    offset += 2
                    values += [group, num]
                    text_args.append("map %d.%d" % (group, num))
                elif a == 'W':
                    group, num = rom.read8(offset), rom.read8(offset + 1)
                    warp = rom.read8(offset + 2)
                    x, y = rom.read16_signed(offset + 3), rom.read16_signed(offset + 5)
                    offset += 7
                    values += [group, num, warp, x, y]
                    text_args.append("map %d.%d warp %d x %d y %d" % (group, num, warp, x, y))
            description = name + ("" if not text_args else " " + " ".join(text_args))
            v0 = values[0] if values else 0
            v1 = values[1] if len(values) > 1 else 0

            # ---- control flow ----
            if opcode == 0x02 or opcode == 0x0D:  # end, endram
                return self.end_script(indent)
            if opcode == 0x03 or opcode == 0x0C:  # return, returnram
                if self.ctx == 0:
                    return self.end_script(indent)
                if indent > self.call_indent[self.ctx]:
                    self.cmd(119, indent, ["return/%d" % self.ctx])
                    self.used_return_labels.add(self.ctx)
                return R_RETURN
            if opcode == 0x04:  # call
                r = self.call(rom, v0, indent, depth)
                if r != R_RETURN:
                    return r
                continue
            if opcode == 0x05:  # goto
                if v0 < 0:
                    self.add_comment(indent, description)
                    return R_STOP
                if not self.enter(v0, indent):
                    return R_JUMP
                offset = v0
                continue
            if opcode in (0x06, 0x07):  # goto_if, call_if
                if v1 < 0:
                    self.add_comment(indent, description)
                    continue
                self.cmd(111, indent, self.branch_parameters(v0, description))
                if opcode == 0x06:
                    self.convert(rom, v1, indent + 1, depth + 1)
                else:
                    self.call(rom, v1, indent + 1, depth)
                self.cmd(0, indent + 1, [])
                self.cmd(412, indent, [])
                continue
            if opcode in (0x08, 0x09):  # gotostd, callstd
                self.std_script(rom, v0, indent)
                if opcode == 0x08:
                    return self.end_script(indent)
                continue
            if opcode in (0x0A, 0x0B):  # gotostd_if, callstd_if
                self.cmd(111, indent, self.branch_parameters(v0, description))
                self.std_script(rom, v1, indent + 1)
                if opcode == 0x0A:
                    self.cmd(115, indent + 1, [])
                self.cmd(0, indent + 1, [])
                self.cmd(412, indent, [])
                continue
            if opcode == 0xB9:  # vgoto (relative to the mystery event script, can not be followed)
                self.add_comment(indent, description + " -- relative jump, stopping here")
                return R_STOP

            # ---- messages ----
            if opcode == 0x0F:  # loadword
                if v0 == 0 and rom.is_rom_pointer(v1 & 0xFFFFFFFF):  # msgbox: loadword 0, text
                    self.add_message(rom, indent, (v1 & 0xFFFFFFFF) - 0x08000000)
                else:
                    self.add_comment(indent, description)
            elif opcode in (0x67, 0x9B) or (opcode in (0xDB, 0xDF) and engine == ENGINE_RSE):
                # message, messageautoscroll, messageinstant, pokenavcall
                self.add_message(rom, indent, v0)
            elif opcode in (0x66, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D):
                # waitmessage, closemessage, lockall, lock, releaseall, release, waitbuttonpress:
                # done by RPG Maker
                pass
            elif opcode == 0x6E:  # yesnobox
                self.add_choices(indent, VAR_RESULT)

            # ---- flags and variables ----
            elif opcode in (0x29, 0x2A, 0x61, 0x62):  # setflag, clearflag, settrainerflag, cleartrainerflag
                flag = v0 if opcode <= 0x2A else TRAINER_FLAGS_START + v0
                if not self.add_switch(indent, flag, opcode in (0x29, 0x61)):
                    self.add_comment(indent, description)
            elif opcode == 0x2B:  # checkflag
                self.last_compare = ("flag", v0)
            elif opcode == 0x60:  # checktrainerflag
                self.last_compare = ("flag", TRAINER_FLAGS_START + v0)
            elif opcode == 0x21:  # compare_var_to_value
                self.last_compare = ("var_value", v0, v1)
            elif opcode == 0x22:  # compare_var_to_var
                self.last_compare = ("var_var", v0, v1)
            elif 0x1B <= opcode <= 0x20:  # compare local / pointer
                self.last_compare = ("other", description)
                self.add_comment(indent, description)
            elif 0x16 <= opcode <= 0x1A:  # setvar, addvar, subvar, copyvar, setorcopyvar
                dest = var_variable(v0)
                src = var_variable(v1) if opcode in (0x19, 0x1A) else 0
                if opcode in (0x16, 0x1A):
                    if src:
                        self.special_vars.pop(v0, None)
                    else:
                        self.special_vars[v0] = v1
                if opcode == 0x1A and 0x8000 <= v0 <= 0x8002 and self.is_std_item_parameter(rom, offset):
                    pass  # giveitem / finditem parameters, used by the callstd
                elif not dest or (opcode == 0x19 and not src):
                    self.add_comment(indent, description)
                else:
                    op = 1 if opcode == 0x17 else (2 if opcode == 0x18 else 0)
                    self.cmd(122, indent, [dest, dest, op, 1 if src else 0, src if src else v1])
            elif opcode == 0x8F:  # random
                v = var_variable(VAR_RESULT)
                if var_variable(v0) or v0 == 0:
                    self.add_comment(indent, description)
                else:
                    self.cmd(122, indent, [v, v, 0, 2, 0, v0 - 1])
            elif opcode == 0x42:  # getplayerxy
                if var_variable(v0) and var_variable(v1):
                    self.cmd(122, indent, [var_variable(v0), var_variable(v0), 0, 6, -1, 0])
                    self.cmd(122, indent, [var_variable(v1), var_variable(v1), 0, 6, -1, 1])
                else:
                    self.add_comment(indent, description)
            elif opcode == 0x28:  # delay
                self.cmd(106, indent, [frames_to_wait(v0)])
            elif opcode == 0x25 and v0 == 0x187 and engine == ENGINE_FRLG and rom.read8(offset) == 0x21 \
                    and rom.read16(offset + 1) == VAR_RESULT and rom.read16(offset + 3) == 2 \
                    and rom.read8(offset + 5) == 0x06 and rom.read8(offset + 6) == 1:
                offset += 11  # goto_if_questlog: the quest log is not replayed in Essentials
            elif opcode == 0x25 and v0 == 0:  # special HealPlayerParty
                self.add_script(indent, "$player.heal_party")

            # ---- items, money, Pokemon ----
            elif opcode in (0x44, 0x45, 0x46, 0x47):  # additem, removeitem, checkitemspace, checkitem
                s = self.item(v0)
                if s is None or var_variable(v1):
                    self.add_comment(indent, description)
                else:
                    function = {0x44: "$bag.add", 0x45: "$bag.remove", 0x46: "$bag.can_add?", 0x47: "$bag.has?"}[opcode]
                    self.set_result(indent, "%s(%s, %d) ? 1 : 0" % (function, s, max(1, v1)))
            elif opcode in (0x90, 0x91):  # addmoney, removemoney
                self.cmd(125, indent, [0 if opcode == 0x90 else 1, 0, v0])
            elif opcode == 0x92:  # checkmoney
                self.set_result(indent, "$player.money >= %d ? 1 : 0" % v0)
            elif opcode in (0xB4, 0xB5):  # addcoins, removecoins
                self.add_script(indent, "$player.coins %s %s" % ("+=" if opcode == 0xB4 else "-=",
                                                                 self.value_expression(v0)))
            elif opcode == 0xB3 and var_variable(v0):  # checkcoins
                self.set_result(indent, "$player.coins", v0)
            elif opcode == 0x86:  # pokemart
                items = []
                pos = v0
                while 0 <= pos < rom.n and len(items) < 100 and rom.read16(pos) != 0:
                    s = self.item(rom.read16(pos))
                    if s is not None:
                        items.append(s)
                    pos += 2
                self.add_script(indent, "pbPokemonMart([%s])" % ", ".join(items))
            elif opcode == 0x79 and self.species(v0) is not None:  # givemon
                s = self.species(v0)
                held = self.item(values[2])
                if held is not None:
                    self.add_script(indent, "pkmn = Pokemon.new(%s, %d); pkmn.item = %s; pbSet(%d, pbAddPokemon(pkmn) ? 0 : 2)"
                                    % (s, v1, held, var_variable(VAR_RESULT)))
                else:
                    self.set_result(indent, "pbAddPokemon(%s, %d) ? 0 : 2" % (s, v1))
            elif opcode == 0x7A and self.species(v0) is not None:  # giveegg
                self.set_result(indent, "pbGenerateEgg(%s) ? 0 : 2" % self.species(v0))
            elif opcode == 0x7B and self.move(values[2]) is not None:  # setmonmove
                self.add_script(indent, "$player.party[%d].moves[%d] = Pokemon::Move.new(%s)" % (v0, v1, self.move(values[2])))
            elif opcode == 0x7C and self.move(v0) is not None:  # checkpartymove
                self.set_result(indent, "$player.party.index { |p| p.hasMove?(%s) } || 6" % self.move(v0))
            elif opcode == 0x43:  # getpartysize
                self.set_result(indent, "$player.party_count")
            elif opcode == 0xA0:  # checkplayergender
                self.set_result(indent, "$player.female? ? 1 : 0")
            elif opcode == 0xB6:  # setwildbattle
                self.wild_battle = (v0, v1)
            elif opcode == 0xB7:  # dowildbattle
                s = self.species(self.wild_battle[0]) if self.wild_battle else None
                if s is None:
                    self.add_comment(indent, description)
                else:
                    self.add_script(indent, "WildBattle.start(%s, %d)" % (s, self.wild_battle[1]))
            elif opcode == 0xA1 and self.species(v0) is not None:  # playmoncry
                self.add_script(indent, "Pokemon.play_cry(%s)" % self.species(v0))

            # ---- string buffers ----
            elif opcode in (0x7D, 0x7E, 0x7F, 0x80, 0x82, 0x83, 0x85, 0xD4 if engine != ENGINE_RSE else 0xE2) and v0 < 3:
                expression = None
                if opcode == 0x7D and self.species(v1) is not None:
                    expression = "GameData::Species.get(%s).name" % self.species(v1)
                elif opcode == 0x7E:
                    expression = "$player.first_pokemon.speciesName"
                elif opcode == 0x7F:
                    expression = "$player.party[%s].name" % self.value_expression(v1)
                elif opcode == 0x80 and self.item(v1) is not None:
                    expression = "GameData::Item.get(%s).name" % self.item(v1)
                elif opcode == 0x82 and self.move(v1) is not None:
                    expression = "GameData::Move.get(%s).name" % self.move(v1)
                elif opcode == 0x83:
                    expression = "%s.to_s" % self.value_expression(v1)
                elif opcode == 0x85:
                    expression = ruby_string(self.message_text(rom, v1))
                elif opcode in (0xD4, 0xE2) and self.item(v1) is not None:
                    expression = "GameData::Item.get(%s).%s" % (self.item(v1), "name" if values[2] == 1 else "name_plural")
                if expression is None:
                    self.add_comment(indent, description)
                else:
                    v = STR_VARIABLE_BASE + v0
                    self.add_script(indent, "pbSet(%d, %s)" % (v, expression))

            # ---- objects and movements ----
            elif opcode == 0x4F or (opcode == 0x50 and (values[2], values[3]) == self.context.map_key):
                self.add_move_route(rom, indent, v0, v1, description)  # applymovement
            elif opcode in (0x51, 0x52):  # waitmovement
                self.cmd(210, indent, [])
            elif opcode == 0x5A:  # faceplayer
                self.add_turn(indent, 0, 25)
            elif opcode == 0x5B and self.character(v0) is not None and v1 in _GBA_DIR:  # turnobject
                self.add_turn(indent, self.character(v0), _RM_TURN[_GBA_DIR[v1]])
            elif opcode == 0x57 and self.character_expression(v0) is not None:  # setobjectxy
                self.add_script(indent, "%s.moveto(%s, %s)" % (self.character_expression(v0), self.value_expression(v1),
                                                               self.value_expression(values[2])))
            elif opcode == 0x53 or (opcode == 0x54 and (v1, values[2]) == self.context.map_key):  # removeobject
                obj = self.context.objects.get(v0)
                if v0 == VAR_LAST_TALKED:
                    obj = (0, self.event_flag())
                if obj is not None and obj[1] != 0 and flag_switch(obj[1]):
                    self.add_switch(indent, obj[1], True)  # the hidden page of the event
                elif obj is not None and obj[0] == 0:
                    self.cmd(116, indent, [])  # erase event
                elif obj is not None:
                    self.add_script(indent, "$game_map.events[%d].erase" % obj[0])
                else:
                    self.add_comment(indent, description)

            # ---- warps ----
            elif opcode in (0x39, 0x3A, 0x3B, 0x3D, 0xD1) or (opcode in (0xD7, 0xE0) and engine == ENGINE_RSE):
                params = self.warp(values[0], values[1], values[2], values[3], values[4], opcode != 0x3A)
                if params is None:
                    self.add_comment(indent, description)
                else:
                    self.cmd(201, indent, params)

            # ---- audio ----
            elif opcode in (0x33, 0x36):  # playbgm, fadenewbgm
                self.add_audio(indent, v0, "bgm", description)
            elif opcode == 0x2F:  # playse
                self.add_audio(indent, v0, "se", description)
            elif opcode == 0x31:  # playfanfare
                self.add_audio(indent, v0, "me", description)
            elif opcode == 0x35:  # fadedefaultbgm
                self.add_script(indent, "$game_map.autoplay")
            elif opcode == 0x37:  # fadeoutbgm
                self.cmd(242, indent, [1])

            # ---- screen ----
            elif opcode == 0x97 or opcode == 0x98 or (opcode == 0xDC and engine == ENGINE_RSE):  # fadescreen
                self.add_fade(indent, v0)
            elif opcode == 0xA4 and v0 < len(_WEATHER) and _WEATHER[v0] >= 0:  # setweather
                self.cmd(236, indent, [_WEATHER[v0], 5, 20])
            elif opcode == 0xA5:  # doweather (setweather changes the weather directly)
                pass

            else:
                self.add_comment(indent, description)


# =====================================================================
# MapToRXIO (maps -> RPG Maker XP / Essentials files)
# =====================================================================

TT_None, TT_Ledge, TT_Grass, TT_Sand, TT_Rock, TT_DeepWater = 0, 1, 2, 3, 4, 5
TT_StillWater, TT_Water, TT_Waterfall, TT_WaterfallCrest, TT_TallGrass = 6, 7, 8, 9, 10
TT_UnderwaterGrass, TT_Ice, TT_Neutral, TT_SootGrass, TT_Bridge, TT_Puddle, TT_NoEffect = 11, 12, 13, 14, 15, 16, 17

_TT_FRLG = {0x02: TT_Grass, 0x10: TT_StillWater, 0x11: TT_Water, 0x12: TT_Water, 0x15: TT_Water, 0x1A: TT_Water,
            0x1B: TT_Water, 0x13: TT_Waterfall, 0x16: TT_Puddle, 0x17: TT_Puddle, 0x21: TT_Sand,
            0x22: TT_UnderwaterGrass, 0x23: TT_Ice, 0x26: TT_Ice, 0x27: TT_Ice,
            0x38: TT_Ledge, 0x39: TT_Ledge, 0x3A: TT_Ledge, 0x3B: TT_Ledge}
_TT_RSE = {0x02: TT_Grass, 0x09: TT_Grass, 0x03: TT_TallGrass, 0x06: TT_Sand, 0x21: TT_Sand, 0x10: TT_StillWater,
           0x11: TT_DeepWater, 0x12: TT_DeepWater, 0x14: TT_DeepWater, 0x15: TT_Water, 0x1A: TT_Water,
           0x13: TT_Waterfall, 0x16: TT_Puddle, 0x17: TT_Puddle, 0x20: TT_Ice, 0x26: TT_Ice, 0x27: TT_Ice,
           0x22: TT_UnderwaterGrass, 0x2A: TT_UnderwaterGrass, 0x24: TT_SootGrass,
           0x38: TT_Ledge, 0x39: TT_Ledge, 0x3A: TT_Ledge, 0x3B: TT_Ledge}


def make_table(x, y, z, values):
    return {"RXClass": "Table", "shitty_num": 3 if (y > 1 or z > 1) else 1, "values": list(values), "x": x, "y": y, "z": z}


def _at(lst, i, default=None):
    """QJsonArray::at with out of range -> undefined"""
    if isinstance(lst, list) and 0 <= i < len(lst):
        return lst[i]
    return default


# Essentials weather of the GBA weather (constants/weather.h), the cycles of Route 119/123 rain half the time
MAP_WEATHER = {3: "Rain,100", 4: "Snow,100", 5: "Storm,100", 6: "Fog,100", 8: "Sandstorm,100", 9: "Fog,100",
               12: "Sun,100", 13: "HeavyRain,100", 15: "Storm,50", 20: "Rain,50", 21: "Rain,50"}
# battle environment of the map types MAP_TYPE_UNDERGROUND and MAP_TYPE_UNDERWATER
MAP_ENVIRONMENTS = {4: "Cave", 5: "Underwater"}


class TilesetTables:
    __slots__ = ('slot_count', 'primary_slots', 'passage_votes', 'attributes', 'top_empty')

    def __init__(self):
        self.slot_count = 0
        self.primary_slots = 0
        self.passage_votes = []
        self.attributes = []
        self.top_empty = []


class MapToRXIO:
    def __init__(self, rom, path, map_data, tileset_pos_information, map_names):
        self.rom = rom
        self.path = path if path.endswith(os.sep) else path + os.sep
        self.map_data = map_data
        self.tileset_pos_information = tileset_pos_information
        self.map_names = map_names
        self.pbs_path = os.path.dirname(os.path.normpath(self.path)) + os.sep + "PBS" + os.sep
        self.names_offset = 999999
        self.engine = EngineInfo()
        self.species_names = []
        self.item_names = []
        self.encounters = []
        self.bgm_names = {}
        self.context = ScriptContext()  # trainers, move names and audio files are set by the ProjectExporter
        self.progress = None
        self.map_num_transformation = {}
        self.names_already_used = {}
        self.tileset_offset_to_id = {}
        self.tileset_tables = {}
        self.map_connections = []
        self.already_connected_maps = set()
        self.town_map = None  # TownMap: MapPosition, MapSize, HealingSpot and town_map.txt

    def terrain_tag(self, behavior):
        if self.engine.engine == ENGINE_FRLG:
            return _TT_FRLG.get(behavior, TT_None)
        if self.engine.engine == ENGINE_RSE:
            return _TT_RSE.get(behavior, TT_None)
        return TT_None

    def is_water(self, behavior):
        return self.terrain_tag(behavior) in (TT_StillWater, TT_Water, TT_DeepWater, TT_Waterfall)

    def is_ledge(self, behavior):
        return self.terrain_tag(behavior) == TT_Ledge

    def mode(self):
        return self.tileset_pos_information.get("@mode", "")

    def tileset_key(self, m):
        if self.mode() == "all-in-one":
            return hexs(m.get("tileset1_offset", 0))
        return hexs(m.get("tileset1_offset", 0)) + "_" + hexs(m.get("tileset2_offset", 0))

    def map_name(self, m):
        index = m.get("name_index", 0) - self.names_offset
        if 0 <= index < len(self.map_names):
            return self.map_names[index]
        return "MAP %d" % m.get("name_index", 0)

    def collect_passages(self):
        infos = self.tileset_pos_information.get("@info", {})
        for key, info in infos.items():
            t = TilesetTables()
            t.slot_count = info.get("slot_count", 0)
            t.primary_slots = info.get("primary_slots", 0)
            t.passage_votes = [0] * t.slot_count
            attributes = info.get("attributes", [])
            top_empty = info.get("top_empty", [])
            for i in range(t.slot_count):
                t.attributes.append(int(_at(attributes, i, 0)) & 0xFFFFFFFF)
                t.top_empty.append(_at(top_empty, i, True))
            self.tileset_tables[key] = t
        for group in self.map_data:
            for m in group:
                t = self.tileset_tables.get(self.tileset_key(m))
                if t is None:
                    continue
                votes = t.passage_votes
                sc = t.slot_count
                for v in m.get("map_data", []):
                    i = v & 0x3FF
                    if i >= sc:
                        continue
                    votes[i] += 1 if (v & 0x0C00) else -1

    def write_data_to_rxio_files(self):
        cnt = 1
        names_offset_given = self.names_offset != 999999
        for i, group in enumerate(self.map_data):
            for j, m in enumerate(group):
                self.map_num_transformation[(i, j)] = cnt
                cnt += 1
                if not names_offset_given:
                    self.names_offset = min(self.names_offset, m.get("name_index", 0))

        self.context.item_names = self.item_names
        self.context.species_names = self.species_names
        self.context.maps = self.map_num_transformation
        for i, group in enumerate(self.map_data):
            for j, m in enumerate(group):
                self.context.warps[(i, j)] = [(w["x"], w["y"]) for w in m.get("warp_events", [])]

        self.collect_passages()
        self.write_tilesets()

        map_infos = {"RXClass": "dictionary"}
        for i, group in enumerate(self.map_data):
            for j, m in enumerate(group):
                map_id = self.map_num_transformation[(i, j)]
                self.context.map_key = (i, j)
                self.write_map(map_id, m)
                if self.progress:
                    self.progress(map_id, cnt - 1)
                name = self.map_name(m)
                parent = 0
                if name not in self.names_already_used:
                    self.names_already_used[name] = map_id
                else:
                    parent = self.names_already_used[name]
                map_infos[str(map_id)] = Factory.map_info(False, name, map_id, parent, 0, 0)
        Writer(map_infos, self.path + "MapInfos.rxdata")
        Writer(self.map_connections, self.path + "map_connections.dat")
        self.write_pbs_files()

    def _extractor(self):
        return ScriptExtractor(self.engine, self.context)

    def write_map(self, mid, m):
        height = m.get("height", 0)
        width = m.get("width", 0)
        map_object = Factory.new_map()
        mode = self.mode()
        key = self.tileset_key(m)
        cells = m.get("map_data", [])
        wh = width * height

        values = [0] * (3 * wh)
        if mode == "all-in-one":
            pos_info = self.tileset_pos_information.get(hexs(m.get("tileset1_offset", 0)), {})
            first_id = pos_info.get("min", 0)
            pos = pos_info.get(hexs(m.get("tileset2_offset", 0)), 0)
            for i in range(wh):
                values[i] = self.transform_map_value(_at(cells, i, 0) & 0x3FF, first_id, pos)
        else:
            t = self.tileset_tables.get(key, TilesetTables())
            layered = mode == "layered"
            top_base = 384 + t.slot_count
            special = 384 + (2 * t.slot_count if layered else t.slot_count)
            blocker, passer = special, special + 1
            for i in range(wh):
                v = _at(cells, i, 0)
                slot = v & 0x3FF
                values[i] = 384 + slot
                if slot >= t.slot_count:
                    continue
                if layered and not t.top_empty[slot]:
                    values[wh + i] = top_base + slot
                behavior = self.engine.behavior(t.attributes[slot])
                water = self.is_water(behavior)
                ledge = self.is_ledge(behavior)
                blocked_tile = t.passage_votes[slot] > 0 or water or ledge
                blocked_cell = (v & 0x0C00) != 0
                if blocked_cell and not blocked_tile:
                    values[2 * wh + i] = blocker
                elif not blocked_cell and blocked_tile and not water and not ledge:
                    values[2 * wh + i] = passer
        map_object["@data"] = make_table(width, height, 3, values)
        map_object["@tileset_id"] = self.tileset_offset_to_id.get(key, 0)
        map_object["@height"] = height
        map_object["@width"] = width

        music = m.get("music_no", 0)
        if music in self.bgm_names:
            map_object["@autoplay_bgm"] = True
            map_object["@bgm"] = Factory.audiofile(self.bgm_names[music], 100, 100)

        events = map_object["@events"]
        event_id = 1
        rom = self.rom

        # GBA local ids of the persons -> RPG Maker event ids (events are numbered warps, signs, triggers, persons)
        first_person = 1 + len(m.get("warp_events", [])) + len(m.get("signposts", [])) + len(m.get("script_events", []))
        self.context.objects = {}
        for i, person in enumerate(m.get("person_events", [])):
            self.context.objects[person["no"]] = (first_person + i, person["person_id"])

        for warp in m.get("warp_events", []):
            while str(event_id) in events:
                event_id += 1
            event = Factory.event(event_id, warp["x"], warp["y"])
            event["@name"] = "Warp"
            tm, tb, tw = warp["target_map"], warp["target_bank"], warp["target_warp_no"]
            target_group = _at(self.map_data, tb, [])
            target_map = _at(target_group, tm, {})
            target_warp = _at(target_map.get("warp_events", []) if isinstance(target_map, dict) else [], tw, {})
            params = [0, self.map_num_transformation.get((tb, tm), 0), target_warp.get("x", 0), target_warp.get("y", 0), 0, 0]
            page = event["@pages"][0]
            page["@list"].insert(0, Factory.event_command(201, 0, params))
            page["@list"].insert(0, Factory.event_command(108, 0, ["Warp Event: map %d.%d warp %d" % (tb, tm, tw)]))
            page["@trigger"] = 1
            events[str(event_id)] = event

        for sign in m.get("signposts", []):
            while str(event_id) in events:
                event_id += 1
            event = Factory.event(event_id, sign["x"], sign["y"])
            page = event["@pages"][0]
            lst = page["@list"]
            typ = sign["signpost_type"]
            if 0 <= typ <= 4:
                so = sign.get("script_offset", 0)
                comment = Factory.event_command(108, 0, ["Signpost Script Offset: %s" % hexs(so)])
                lst = self._extractor().convert_script_to_rpgmaker_event_list(rom, so, mid, event_id)
                lst.insert(0, comment)
                event["@name"] = "Sign"
            elif 5 <= typ <= 7:
                item = sign.get("item_id", 0)
                quantity = sign.get("quantity", sign.get("amount", 0))
                lst.insert(0, Factory.event_command(108, 0, ["Item found: item_id: %d, hidden_id: %d, amount: %d"
                                                             % (item, sign.get("hidden_id", 0), quantity)]))
                if 0 < item < len(self.item_names) and self.item_names[item] != '':
                    event["@name"] = "HiddenItem"
                    q = max(1, sign.get("quantity", 1))
                    s = "pbItemBall(:%s, %d)" % (self.item_names[item], q) if q > 1 else "pbItemBall(:%s)" % self.item_names[item]
                    lst.insert(1, Factory.event_command(355, 0, [s]))
            page["@list"] = lst
            events[str(event_id)] = event

        for se in m.get("script_events", []):
            while str(event_id) in events:
                event_id += 1
            event = Factory.event(event_id, se["x"], se["y"])
            event["@name"] = "Trigger"
            page = event["@pages"][0]
            comment = Factory.event_command(108, 0, ["Script Event Offset: %s" % hexs(se["script_offset"])])
            cond = Factory.event_command(108, 0, ["Runs if var 0x%04x == %d" % (se["var_num"], se["var_value"])])
            lst = self._extractor().convert_script_to_rpgmaker_event_list(rom, se["script_offset"], mid, event_id)
            v = var_variable(se["var_num"])
            if v:
                lst[0:0] = [Factory.event_command(111, 0, [1, v, 0, se["var_value"], 5]),
                            Factory.event_command(115, 1, []), Factory.event_command(0, 1, []),
                            Factory.event_command(412, 0, [])]
            lst.insert(0, cond)
            lst.insert(0, comment)
            page["@list"] = lst
            page["@trigger"] = 1
            page["@through"] = True
            events[str(event_id)] = event

        for person in m.get("person_events", []):
            while str(event_id) in events:
                event_id += 1
            event = Factory.event(event_id, person["x"], person["y"])
            page = event["@pages"][0]
            movement_type = person["movement_type"]
            direction = 2
            if movement_type == 0x09:
                direction = 4
            elif movement_type == 0x0A:
                direction = 6
            elif movement_type == 0x07:
                direction = 8
            page["@graphic"] = Factory.page_graphic("char%03d" % person["pic_no"], 0, 0, direction, 255, 0, 0)
            if 0x02 <= movement_type <= 0x06:
                page["@move_type"] = 1
            extractor = self._extractor()
            lst = extractor.convert_script_to_rpgmaker_event_list(rom, person["script_offset"], mid, event_id)
            lst.insert(0, Factory.event_command(108, 0, ["Person Script Offset: %s" % hexs(person["script_offset"])]))
            line = 1
            flag = person["person_id"]
            if flag != 0:
                lst.insert(line, Factory.event_command(108, 0, ["Hidden if flag 0x%04x (switch %d) is set"
                                                                % (flag, flag_switch(flag))]))
                line += 1
            if person["trainer"] != 0:
                lst.insert(line, Factory.event_command(108, 0, ["Trainer: sight range %d" % person["view_radius"]]))
                line += 1
                event["@name"] = "Trainer(%d)" % person["view_radius"]
            page["@list"] = lst
            if person["trainer"] != 0 and extractor.trainer_switch:
                # Essentials trainer: "Event Touch" while not defeated, "Action Button" afterwards
                page["@trigger"] = 2
                beaten = dict(page)
                beaten["@trigger"] = 0
                beaten["@condition"] = Factory.page_condition(False, True, False, False, 0, extractor.trainer_switch,
                                                              1, 1, 0)
                event["@pages"].append(beaten)
            if flag != 0 and flag_switch(flag):
                hidden = Factory.event_page(False, False, False, False, True, 0, 3, 3, 0,
                                            Factory.page_condition(False, True, False, False, 0, flag_switch(flag),
                                                                   1, 1, 0),
                                            [Factory.empty_event_command()],
                                            Factory.page_graphic("", 0, 0, 2, 255, 0, 0),
                                            Factory.move_route(True, False))
                event["@pages"].append(hidden)
            events[str(event_id)] = event

        Writer(map_object, self.path + "Map%03d.rxdata" % mid)

        for c in m.get("map_connections", []):
            target_key = (c["bank"], c["map"])
            if target_key not in self.map_num_transformation:
                continue
            target = self.map_num_transformation[target_key]
            if (mid, target) in self.already_connected_maps or (target, mid) in self.already_connected_maps:
                continue
            dirs = {1: ("S", "N"), 2: ("N", "S"), 3: ("W", "E"), 4: ("E", "W")}
            if c["direction"] not in dirs:
                continue
            d, d_op = dirs[c["direction"]]
            self.already_connected_maps.add((mid, target))
            self.map_connections.append([mid, d, c["offset"], target, d_op, 0])

    def write_tilesets(self):
        tilesets = [None]
        mode = self.mode()
        if mode in ("individual", "layered"):
            keys = [str(k) for k in self.tileset_pos_information.get("@list", [])]
        elif mode == "all-in-one":
            keys = [k for k in sorted(self.tileset_pos_information) if not k.startswith("@")]
        else:
            keys = []
        for i, key in enumerate(keys):
            tileset = Factory.new_tileset(i + 1)
            tileset["@name"] = key
            tileset["@tileset_name"] = "tileset_" + key
            self.tileset_offset_to_id[key] = i + 1
            t = self.tileset_tables.get(key, TilesetTables())
            if mode == "layered":
                tiles = 2 * t.slot_count + 8
            elif mode == "individual":
                tiles = t.slot_count + 8
            else:
                pos = self.tileset_pos_information.get(key, {})
                mx = pos.get("min", 0)
                for k in pos:
                    if k != "min":
                        mx = max(mx, pos[k] + 512)
                tiles = mx
            size = 384 + tiles
            passages = [0] * size
            priorities = [0] * size
            terrain = [0] * size
            priorities[0] = 5
            if mode != "all-in-one":
                layered = mode == "layered"
                for s in range(t.slot_count):
                    attr = t.attributes[s]
                    behavior = self.engine.behavior(attr)
                    blocked = t.passage_votes[s] > 0 or self.is_water(behavior) or self.is_ledge(behavior)
                    tag = self.terrain_tag(behavior)
                    passages[384 + s] = 0x0F if blocked else 0
                    terrain[384 + s] = tag
                    if layered:
                        top = 384 + t.slot_count + s
                        passages[top] = passages[384 + s]
                        terrain[top] = tag
                        priorities[top] = 0 if self.engine.layer_type(attr) == 1 else 1
                special = 384 + (2 * t.slot_count if layered else t.slot_count)
                passages[special] = 0x0F
                passages[special + 1] = 0
            tileset["@passages"] = make_table(size, 1, 1, passages)
            tileset["@priorities"] = make_table(size, 1, 1, priorities)
            tileset["@terrain_tags"] = make_table(size, 1, 1, terrain)
            tilesets.append(tileset)
        Writer(tilesets, self.path + "Tilesets.rxdata")

    def dive_map(self, key):
        """map id of the map reached by diving / emerging (CONNECTION_DIVE 5, CONNECTION_EMERGE 6)"""
        for c in self.map_data[key[0]][key[1]].get("map_connections", []):
            target = (c["bank"], c["map"])
            if c["direction"] in (5, 6) and target in self.map_num_transformation:
                return self.map_num_transformation[target]
        return 0

    def write_pbs_files(self):
        mkpath(self.pbs_path)
        header = "# See the documentation on the wiki to learn how to edit this file.\n"

        out = [header]
        for c in self.map_connections:
            out.append("%03d,%s,%d,%03d,%s,%d\n" % (c[0], c[1], c[2], c[3], c[4], c[5]))
        write_text(self.pbs_path + "map_connections.txt", ''.join(out))

        out = [header]
        for i, group in enumerate(self.map_data):
            for j, m in enumerate(group):
                mid = self.map_num_transformation.get((i, j), 0)
                typ = m.get("map_type", 0)
                outdoor = typ in (1, 2, 3, 6)
                out.append("#-------------------------------\n")
                out.append("[%03d]   # %d.%d\n" % (mid, i, j))
                out.append("Name = " + self.map_name(m) + "\n")
                if outdoor:
                    out.append("Outdoor = true\n")
                if m.get("show_map_name", 0):
                    out.append("ShowArea = true\n")
                if m.get("allow_cycling", 0) and not outdoor:
                    out.append("Bicycle = true\n")
                town = self.town_map.metadata_lines((i, j)) if self.town_map else {}
                if "HealingSpot" in town:
                    out.append("HealingSpot = " + town["HealingSpot"] + "\n")
                weather = MAP_WEATHER.get(m.get("weather", 0))
                if weather:
                    out.append("Weather = " + weather + "\n")
                if "MapPosition" in town:
                    out.append("MapPosition = " + town["MapPosition"] + "\n")
                dive = self.dive_map((i, j))
                if dive:
                    out.append("DiveMap = %d\n" % dive)
                if m.get("cave", 0) == 1:
                    out.append("DarkMap = true\n")
                if "MapSize" in town:
                    out.append("MapSize = " + town["MapSize"] + "\n")
                if typ in MAP_ENVIRONMENTS:
                    out.append("Environment = " + MAP_ENVIRONMENTS[typ] + "\n")
        write_text(self.pbs_path + "map_metadata.txt", ''.join(out))
        if self.town_map and self.town_map.regions:
            write_text(self.pbs_path + "town_map.txt", self.town_map.pbs())

        if self.encounters and self.species_names:
            out = [header]
            land = [20, 20, 10, 10, 10, 10, 5, 5, 4, 4, 1, 1]
            water = [60, 30, 5, 4, 1]
            old_rod, good_rod, super_rod = [70, 30], [60, 20, 20], [40, 40, 15, 4, 1]
            by_map = {}
            for e in self.encounters:
                k = (e["bank"], e["map"])
                if k not in self.map_num_transformation:
                    continue
                mid = self.map_num_transformation[k]
                if mid not in by_map:
                    by_map[mid] = e

            def write_type(typ, rate, mons, first, probs):
                entries = []
                for s in range(len(probs)):
                    mm = _at(mons, first + s, [])
                    species = _at(mm, 2, 0)
                    if species <= 0 or species >= len(self.species_names) or self.species_names[species] == '':
                        continue
                    text = "%s,%d" % (self.species_names[species], _at(mm, 0, 0))
                    if _at(mm, 1, 0) != _at(mm, 0, 0):
                        text += ",%d" % _at(mm, 1, 0)
                    merged = False
                    for en in entries:
                        if en[0] == text:
                            en[1] += probs[s]
                            merged = True
                    if not merged:
                        entries.append([text, probs[s]])
                if not entries:
                    return
                out.append("%s,%d\n" % (typ, rate))
                for text, p in entries:
                    out.append("    %d,%s\n" % (p, text))

            for mid in sorted(by_map):
                e = by_map[mid]
                m = _at(_at(self.map_data, e["bank"], []), e["map"], {})
                typ = m.get("map_type", 0)
                cave = typ == 4 or m.get("cave", 0) != 0
                indoor = typ == 8
                out.append("#-------------------------------\n")
                out.append("[%03d] # %s\n" % (mid, self.map_name(m)))
                if "land" in e:
                    t = e["land"]
                    write_type("Cave" if cave else ("Cave" if indoor else "Land"), t["rate"], t["mons"], 0, land)
                if "water" in e:
                    write_type("Water", e["water"]["rate"], e["water"]["mons"], 0, water)
                if "rock_smash" in e:
                    write_type("RockSmash", e["rock_smash"]["rate"], e["rock_smash"]["mons"], 0, water)
                if "fishing" in e:
                    t = e["fishing"]
                    write_type("OldRod", t["rate"], t["mons"], 0, old_rod)
                    write_type("GoodRod", t["rate"], t["mons"], 2, good_rod)
                    write_type("SuperRod", t["rate"], t["mons"], 5, super_rod)
            write_text(self.pbs_path + "encounters.txt", ''.join(out))

    @staticmethod
    def transform_map_value(value, first_id, pos):
        if value >= first_id:
            return 384 + value - first_id + pos
        return 384 + value


# =====================================================================
# TownMap: region map of the ROM -> town_map.txt, Graphics/UI/Town Map/mapRegionN.png,
# MapPosition / MapSize / HealingSpot in map_metadata.txt
# =====================================================================

class RGBImage:
    """24 bit image (for images with more than 256 colors)"""
    __slots__ = ('w', 'h', 'pix')

    def __init__(self, w, h, color=(0, 0, 0)):
        self.w = w
        self.h = h
        self.pix = bytearray(bytes(color[:3]) * (w * h))

    def set(self, x, y, color):
        if 0 <= x < self.w and 0 <= y < self.h:
            o = 3 * (y * self.w + x)
            self.pix[o:o + 3] = bytes(color[:3])

    def fill(self, x, y, w, h, color):
        for yy in range(max(0, y), min(self.h, y + h)):
            for xx in range(max(0, x), min(self.w, x + w)):
                self.set(xx, yy, color)

    def save(self, path):
        try:
            PILImage.frombytes('RGB', (self.w, self.h), bytes(self.pix)).convert('RGBA').save(path)
            return True
        except OSError:
            return False


OUTDOOR_MAP_TYPES = (1, 2, 3, 6)  # MAP_TYPE_TOWN, CITY, ROUTE, OCEAN_ROUTE
TOWN_MAP_SQUARE = 16              # Essentials: 16x16 pixels per town map square
TOWN_MAP_WIDTH, TOWN_MAP_HEIGHT = 30, 20  # squares of an Essentials town map image (480x320)
TOWN_MAP_BACKGROUND = (40, 80, 136)
TOWN_MAP_TOWN_BORDER = (232, 64, 48)
TOWN_MAP_DUNGEON = (152, 96, 48)
TOWN_MAP_DUNGEON_BORDER = (56, 32, 16)


class TownMap:
    """
    Town map of the ROM.

    Ruby/Sapphire/Emerald: gRegionMapEntries (the map name table) contain the rectangle of every map section
    on the 28x15 region map. FireRed/LeafGreen: sRegionMapSections_<region>[2][15][22] (layer 0 map, layer 1
    dungeons) are found as byte arrays that contain only map section ids and MAPSEC_NONE (= first id after the
    map names). The heal locations (struct HealLocation {s8 group, num; u16 x, y} with 2 bytes padding) are the
    longest table of valid map positions of which most are in front of a door (warp at x, y-1).
    The image is drawn from the maps: every square shows the average colors of the maps of its section, the
    maps are arranged by their connections.
    """

    def __init__(self, rom, analysis, map_data, map_names, names_offset, engine):
        self.rom = rom
        self.analysis = analysis
        self.map_data = map_data
        self.map_names = map_names
        self.names_offset = names_offset
        self.engine = engine
        self.ids = {}
        n = 1
        for g, group in enumerate(map_data):
            for i in range(len(group)):
                self.ids[(g, i)] = n
                n += 1
        self.section_maps = {}  # section -> [(group, num)]
        for g, group in enumerate(map_data):
            for i, m in enumerate(group):
                self.section_maps.setdefault(m.get("name_index", 0), []).append((g, i))
        self.regions = []    # {"w", "h", "ox", "oy", "map": {(x, y): [sections]}, "dungeon": {(x, y): [sections]}}
        self.sections = {}   # section -> (region, [(x, y)], dungeon)
        self.underwater = set()  # sections with only underwater maps (MapPosition only, no town map point)
        self.find_layout()
        self.heal_locations = self.find_heal_locations()
        self.healing_spots = {}  # (group, num) of the Pokemon Center -> (map id, x, y) in front of its door
        self.section_heal = {}   # section -> (map id, x, y)
        for g, i, x, y in self.heal_locations:
            m = map_data[g][i]
            for w in m.get("warp_events", []):
                if w["x"] == x and w["y"] == y - 1:
                    key = (w["target_bank"], w["target_map"])
                    if key in self.ids and key not in self.healing_spots:
                        self.healing_spots[key] = (self.ids[(g, i)], x, y)
                    break
            sec = m.get("name_index", 0)
            if sec not in self.section_heal:
                self.section_heal[sec] = (self.ids[(g, i)], x, y)
        self.place_maps()
        self.positions = {}  # (group, num) -> (region, x, y, width, cells string or "")
        self.compute_positions()

    # ---- tables ----

    def section_name(self, sec):
        index = sec - self.names_offset
        name = self.map_names[index] if 0 <= index < len(self.map_names) else ""
        return qt_simplified(proper_case(qt_trimmed(name)).replace(",", " "))

    def is_outdoor(self, key):
        return self.map_data[key[0]][key[1]].get("map_type", 0) in OUTDOOR_MAP_TYPES

    def find_layout(self):
        rom = self.rom
        a = self.analysis
        used = sorted(self.section_maps)
        if a.map_names < 0 or not used:
            return
        if not a.map_names_fr_format:
            # RSE: struct RegionMapLocation {u8 x, y, width, height; const u8 *name}
            count = OffsetFinder().count_region_map_locations(rom, a.map_names)
            rects = {}
            for sec in used:
                index = sec - self.names_offset
                if 0 <= index < count:
                    e = a.map_names + 8 * index
                    rects[sec] = (rom.read8(e), rom.read8(e + 1), rom.read8(e + 2), rom.read8(e + 3))
            # sections that are not on the map are at 0,0 (INSIDE_OF_TRUCK, SECRET_BASE, ...)
            if sum(1 for r in rects.values() if r == (0, 0, 1, 1)) > 1:
                rects = {s: r for s, r in rects.items() if r != (0, 0, 1, 1)}
            if not rects:
                return
            w = max(r[0] + r[2] for r in rects.values())
            h = max(r[1] + r[3] for r in rects.values())
            region = self.new_region(w, h)
            for sec in sorted(rects):
                x, y, rw, rh = rects[sec]
                cells = [(cx, cy) for cy in range(y, y + rh) for cx in range(x, x + rw)]
                dungeon = not any(self.is_outdoor(k) for k in self.section_maps[sec])
                self.add_section(region, sec, cells, dungeon)
            return
        # FRLG: u8 sRegionMapSections_<region>[LAYER_COUNT][MAP_HEIGHT][MAP_WIDTH]
        w, h = 22, 15
        size = 2 * w * h
        none = self.names_offset + OffsetFinder().count_name_pointers(rom, a.map_names)
        found = []
        for target in sorted(set(t for _, t in rom.pointer_list())):
            if target + size > rom.n or (found and target < found[-1] + size):
                continue
            data = rom.d[target:target + size]
            cells = sum(1 for v in data[:size // 2] if v != none)
            if data.count(none) * 2 < size or cells < 5:
                continue
            if all(v == none or self.names_offset <= v < none for v in set(data)):
                found.append(target)
        for target in found:
            data = rom.d[target:target + size]
            region = self.new_region(w, h)
            for layer in range(2):
                cells = {}
                for i in range(w * h):
                    sec = data[layer * w * h + i]
                    if sec != none and sec in self.section_maps:
                        cells.setdefault(sec, []).append((i % w, i // w))
                for sec in sorted(cells):
                    self.add_section(region, sec, cells[sec], layer == 1)

    def new_region(self, w, h):
        r = {"w": w, "h": h, "ox": max(0, (TOWN_MAP_WIDTH - w) // 2), "oy": max(0, (TOWN_MAP_HEIGHT - h) // 2),
             "map": {}, "dungeon": {}}
        self.regions.append(r)
        return len(self.regions) - 1

    def add_section(self, region, sec, cells, dungeon):
        if sec in self.sections or not cells:
            return
        self.sections[sec] = (region, cells, dungeon)
        if all(self.map_data[k[0]][k[1]].get("map_type", 0) == 5 for k in self.section_maps[sec]):
            self.underwater.add(sec)
            return
        grid = self.regions[region]["dungeon" if dungeon else "map"]
        for c in cells:
            grid.setdefault(c, []).append(sec)

    def find_heal_locations(self):
        """[(group, num, x, y)]"""
        rom = self.rom
        maps = self.map_data

        def entry(p):
            g, n, x, y = rom.read8(p), rom.read8(p + 1), rom.read16(p + 2), rom.read16(p + 4)
            if rom.read16(p + 6) != 0 or g >= len(maps) or n >= len(maps[g]):
                return None
            m = maps[g][n]
            if x >= m.get("width", 0) or y >= m.get("height", 0):
                return None
            door = any(w["x"] == x and w["y"] == y - 1 for w in m.get("warp_events", []))
            return g, n, x, y, door

        best, best_score = -1, (0, 0)
        for target in sorted(set(t for _, t in rom.pointer_list())):
            for start in (target, target + 8):
                if start % 4:
                    continue
                count = doors = 0
                p = start
                while count < 256:
                    e = entry(p)
                    if e is None:
                        break
                    count += 1
                    doors += e[4]
                    p += 8
                if count >= 4 and 2 * doors >= count and (doors, count) > best_score:
                    best, best_score = start, (doors, count)
        result = []
        for i in range(best_score[1]):
            e = entry(best + 8 * i)
            result.append(e[:4])
        return result

    # ---- map positions ----

    def place_maps(self):
        """outdoor maps -> (component, x, y) in metatiles, arranged by their connections"""
        self.placement = {}
        component = 0
        for g, group in enumerate(self.map_data):
            for i in range(len(group)):
                if (g, i) in self.placement or not self.is_outdoor((g, i)):
                    continue
                self.placement[(g, i)] = (component, 0, 0)
                queue = [(g, i)]
                while queue:
                    key = queue.pop(0)
                    _, x, y = self.placement[key]
                    m = self.map_data[key[0]][key[1]]
                    for c in m.get("map_connections", []):
                        t = (c["bank"], c["map"])
                        if t not in self.ids or t in self.placement or not self.is_outdoor(t):
                            continue
                        tm = self.map_data[t[0]][t[1]]
                        d, off = c["direction"], c["offset"]
                        if d == 1:    # south
                            pos = (x + off, y + m.get("height", 0))
                        elif d == 2:  # north
                            pos = (x + off, y - tm.get("height", 0))
                        elif d == 3:  # west
                            pos = (x - tm.get("width", 0), y + off)
                        elif d == 4:  # east
                            pos = (x + m.get("width", 0), y + off)
                        else:
                            continue
                        self.placement[t] = (component, pos[0], pos[1])
                        queue.append(t)
                component += 1

    def section_world(self, sec):
        """outdoor maps of a section (in the component of its largest map) and their bounding box"""
        keys = [k for k in self.section_maps.get(sec, []) if k in self.placement]
        if not keys:
            return [], None
        largest = max(keys, key=lambda k: (self.map_data[k[0]][k[1]].get("width", 0) *
                                           self.map_data[k[0]][k[1]].get("height", 0), -self.ids[k]))
        comp = self.placement[largest][0]
        keys = [k for k in keys if self.placement[k][0] == comp]
        x0 = min(self.placement[k][1] for k in keys)
        y0 = min(self.placement[k][2] for k in keys)
        x1 = max(self.placement[k][1] + self.map_data[k[0]][k[1]].get("width", 0) for k in keys)
        y1 = max(self.placement[k][2] + self.map_data[k[0]][k[1]].get("height", 0) for k in keys)
        if x1 <= x0 or y1 <= y0:
            return [], None
        return keys, (x0, y0, x1, y1)

    @staticmethod
    def cell_box(cells):
        x0 = min(c[0] for c in cells)
        y0 = min(c[1] for c in cells)
        return x0, y0, max(c[0] for c in cells) + 1 - x0, max(c[1] for c in cells) + 1 - y0

    def compute_positions(self):
        for sec in sorted(self.sections):
            region, cells, dungeon = self.sections[sec]
            r = self.regions[region]
            cx, cy, cw, ch = self.cell_box(cells)
            first = min(cells, key=lambda c: (c[1], c[0]))
            keys, box = ([], None) if dungeon else self.section_world(sec)
            for key in self.section_maps[sec]:
                pos = (region, r["ox"] + first[0], r["oy"] + first[1], 0, "")
                if key in keys:
                    m = self.map_data[key[0]][key[1]]
                    _, mx, my = self.placement[key]
                    bw, bh = box[2] - box[0], box[3] - box[1]
                    x0 = (mx - box[0]) * cw // bw
                    y0 = (my - box[1]) * ch // bh
                    x1 = max(x0 + 1, ((mx + m.get("width", 0) - box[0]) * cw + bw - 1) // bw)
                    y1 = max(y0 + 1, ((my + m.get("height", 0) - box[1]) * ch + bh - 1) // bh)
                    mask = ''.join('1' if (cx + x, cy + y) in cells else '0'
                                   for y in range(y0, y1) for x in range(x0, x1))
                    if '1' in mask:
                        size = (x1 - x0, mask) if len(mask) > 1 else (0, "")
                        pos = (region, r["ox"] + cx + x0, r["oy"] + cy + y0) + size
                self.positions[key] = pos

    def metadata_lines(self, key):
        """MapPosition / MapSize / HealingSpot lines for map_metadata.txt"""
        result = {}
        if key in self.healing_spots:
            result["HealingSpot"] = "%d,%d,%d" % self.healing_spots[key]
        if key in self.positions:
            p = self.positions[key]
            result["MapPosition"] = "%d,%d,%d" % p[:3]
            if p[3] > 0:
                result["MapSize"] = "%d,%s" % (p[3], p[4])
        return result

    # ---- town_map.txt ----

    def pbs(self):
        out = ["# See the documentation on the wiki to learn how to edit this file.\n"]
        for index, r in enumerate(self.regions):
            out.append("#-------------------------------\n")
            out.append("[%d]\n" % index)
            out.append("Name = Region %d\n" % index)
            out.append("Filename = mapRegion%d.png\n" % index)
            cells = sorted(set(r["map"]) | set(r["dungeon"]), key=lambda c: (c[1], c[0]))
            for c in cells:
                outdoor = self.smallest(r["map"].get(c, []))
                dungeon = self.smallest(r["dungeon"].get(c, []))
                sec = outdoor if outdoor is not None else dungeon
                line = "Point = %d,%d,%s" % (r["ox"] + c[0], r["oy"] + c[1], self.section_name(sec))
                poi = self.section_name(dungeon) if outdoor is not None and dungeon is not None else ""
                heal = self.section_heal.get(sec)
                if heal:
                    line += ",%s,%d,%d,%d" % ((poi,) + heal)
                elif poi:
                    line += "," + poi
                out.append(line + "\n")
        return ''.join(out)

    def smallest(self, sections):
        if not sections:
            return None
        return min(sections, key=lambda s: (len(self.sections[s][1]), s))

    # ---- image ----

    def render(self, tileset_exporter, path):
        """writes path + mapRegionN.png"""
        rom = self.rom
        te = tileset_exporter
        colors = {}  # (primary, secondary) -> [(r, g, b) per metatile]

        def metatile_colors(m):
            key = (m.get("tileset1_offset", 0), m.get("tileset2_offset", 0))
            if key not in colors:
                pair = te.render_pair(rom, key[0], key[1])
                comb = pair.combined()
                pal = list(comb.pal)
                pal[0] = gba_color(rom.read16(te.tileset_info(key[0]).get("palette_offset", 0)))
                lst = []
                for mt in range(pair.slot_count):
                    o = 16 * (mt // 8) * comb.w + 16 * (mt % 8)
                    data = b''.join(bytes(comb.pix[o + row * comb.w:o + row * comb.w + 16]) for row in range(16))
                    r = g = b = 0
                    for c in set(data):
                        n = data.count(c)
                        col = pal[c] if c < len(pal) else (0, 0, 0, 255)
                        r += col[0] * n
                        g += col[1] * n
                        b += col[2] * n
                    lst.append(((r + 128) >> 8, (g + 128) >> 8, (b + 128) >> 8))
                colors[key] = (lst, pal[0])
            return colors[key]

        for index, reg in enumerate(self.regions):
            img = RGBImage(max(TOWN_MAP_WIDTH, reg["w"]) * TOWN_MAP_SQUARE,
                           max(TOWN_MAP_HEIGHT, reg["h"]) * TOWN_MAP_SQUARE, TOWN_MAP_BACKGROUND)
            secs = [s for s in self.sections if self.sections[s][0] == index and not self.sections[s][2]]
            secs.sort(key=lambda s: (-len(self.sections[s][1]), s))
            for sec in secs:
                self.render_section(img, reg, sec, metatile_colors)
            for sec in secs:
                if any(self.map_data[k[0]][k[1]].get("map_type", 0) in (1, 2) for k in self.section_maps[sec]):
                    self.draw_border(img, reg, self.sections[sec][1], TOWN_MAP_TOWN_BORDER)
            dungeons = [s for s in self.sections if self.sections[s][0] == index and self.sections[s][2] and
                        s not in self.underwater]
            for sec in sorted(dungeons):
                for c in self.sections[sec][1]:
                    x = (reg["ox"] + c[0]) * TOWN_MAP_SQUARE + 4
                    y = (reg["oy"] + c[1]) * TOWN_MAP_SQUARE + 4
                    img.fill(x, y, 8, 8, TOWN_MAP_DUNGEON_BORDER)
                    img.fill(x + 1, y + 1, 6, 6, TOWN_MAP_DUNGEON)
            img.save(path + "mapRegion%d.png" % index)

    def render_section(self, img, reg, sec, metatile_colors):
        _, cells, _ = self.sections[sec]
        keys, box = self.section_world(sec)
        if not keys:
            return
        # metatile colors of the world box
        bw, bh = box[2] - box[0], box[3] - box[1]
        grid = [None] * (bw * bh)
        for key in sorted(keys, key=lambda k: self.ids[k]):
            m = self.map_data[key[0]][key[1]]
            lst, backdrop = metatile_colors(m)
            _, mx, my = self.placement[key]
            w, h = m.get("width", 0), m.get("height", 0)
            data = m.get("map_data", [])
            for y in range(h):
                for x in range(w):
                    v = data[y * w + x] & 0x3FF if y * w + x < len(data) else 0x3FF
                    col = lst[v] if v < len(lst) else backdrop[:3]
                    grid[(my - box[1] + y) * bw + (mx - box[0] + x)] = col
        cx, cy, cw, ch = self.cell_box(cells)
        dw, dh = cw * TOWN_MAP_SQUARE, ch * TOWN_MAP_SQUARE
        cellset = set(cells)
        for py in range(dh):
            sy0 = py * bh // dh
            sy1 = max(sy0 + 1, (py + 1) * bh // dh)
            for px in range(dw):
                if (cx + px // TOWN_MAP_SQUARE, cy + py // TOWN_MAP_SQUARE) not in cellset:
                    continue
                sx0 = px * bw // dw
                sx1 = max(sx0 + 1, (px + 1) * bw // dw)
                r = g = b = n = 0
                for sy in range(sy0, sy1):
                    row = sy * bw
                    for sx in range(sx0, sx1):
                        col = grid[row + sx]
                        if col is not None:
                            r += col[0]
                            g += col[1]
                            b += col[2]
                            n += 1
                if n:
                    img.set((reg["ox"] + cx) * TOWN_MAP_SQUARE + px, (reg["oy"] + cy) * TOWN_MAP_SQUARE + py,
                            ((r + n // 2) // n, (g + n // 2) // n, (b + n // 2) // n))

    @staticmethod
    def draw_border(img, reg, cells, color):
        cellset = set(cells)
        s = TOWN_MAP_SQUARE
        for c in cells:
            x = (reg["ox"] + c[0]) * s
            y = (reg["oy"] + c[1]) * s
            if (c[0], c[1] - 1) not in cellset:
                img.fill(x, y, s, 2, color)
            if (c[0], c[1] + 1) not in cellset:
                img.fill(x, y + s - 2, s, 2, color)
            if (c[0] - 1, c[1]) not in cellset:
                img.fill(x, y, 2, s, color)
            if (c[0] + 1, c[1]) not in cellset:
                img.fill(x + s - 2, y, 2, s, color)


# =====================================================================
# PokemonExporter / TrainerExporter
# =====================================================================

class PokemonExporter:
    def __init__(self, rom, output):
        self.rom = rom
        self.output = output
        self.pokemon_names = []
        self.essentials_names = []
        self.essentials_names_enabled = True
        self.scale_sprites = True

    def find_pokemon_names(self, offset, count=-1):
        rom = self.rom
        start = offset
        while rom.read8(start) == 0xFF and start - offset < 11:
            start += 1
        if count < 0:
            count = OffsetFinder().count_species(rom, offset)
        self.pokemon_names = [qt_trimmed(rom.read_fixed_text(start + 11 * i, 11)) for i in range(count)]
        self.essentials_names = essentials_internal_names(self.pokemon_names)
        if self.essentials_names:
            self.essentials_names[0] = ""
        return self.pokemon_names

    def file_name(self, species):
        if self.essentials_names_enabled:
            return self.essentials_names[species] if species < len(self.essentials_names) else ""
        return self.pokemon_names[species] if species < len(self.pokemon_names) else ""

    def sprite(self, table_offset, palette_table_offset, species):
        rom = self.rom
        pic = rom.read_offset(table_offset + 8 * species)
        pal_offset = rom.read_offset(palette_table_offset + 8 * species)
        if pic < 0 or pal_offset < 0:
            return None
        img = gba_image(rom, gba_palette(rom, pal_offset, True), pic, 64, 64)
        return img.scaled2() if self.scale_sprites else img

    def icon(self, icon_offset, icon_palette_index_offset, icon_palette_offset, species):
        rom = self.rom
        data = rom.read_offset(icon_offset + 4 * species)
        pal_index = rom.read8(icon_palette_index_offset + species)
        pal_offset = rom.read_offset(icon_palette_offset + 8 * pal_index)
        if data < 0 or pal_offset < 0:
            return None
        pal = gba_palette(rom, pal_offset, False)
        frames = gba_image(rom, pal, data, 32, 64, False)
        img = Image(64, 32, pal)
        img.draw(frames.copy(0, 0, 32, 32), 0, 0)
        img.draw(frames.copy(0, 32, 32, 32), 32, 0)
        return img.scaled2() if self.scale_sprites else img

    def export_basic_pokemon_sprites(self, front_offset, back_offset, pal_offset, pal_shiny_offset):
        sep = os.sep
        path = self.output + "Graphics" + sep + "Pokemon" + sep
        targets = ((front_offset, pal_offset, path + "Front" + sep), (back_offset, pal_offset, path + "Back" + sep),
                   (front_offset, pal_shiny_offset, path + "Front shiny" + sep),
                   (back_offset, pal_shiny_offset, path + "Back shiny" + sep))
        for i in range(len(self.pokemon_names)):
            name = self.file_name(i)
            if not name:
                continue
            for table, pal, folder in targets:
                img = self.sprite(table, pal, i)
                if img is not None:
                    img.save(folder + name + ".png")

    def export_icons(self, icon_offset, icon_palette_index_offset, icon_palette_offset):
        if icon_offset < 0 or icon_palette_index_offset < 0 or icon_palette_offset < 0:
            return
        sep = os.sep
        path = self.output + "Graphics" + sep + "Pokemon" + sep + "Icons" + sep
        mkpath(path)
        for i in range(len(self.pokemon_names)):
            name = self.file_name(i)
            if not name:
                continue
            img = self.icon(icon_offset, icon_palette_index_offset, icon_palette_offset, i)
            if img is not None:
                img.save(path + name + ".png")


class TrainerExporter:
    def __init__(self, rom, output):
        self.rom = rom
        self.output_dir = output
        self.scale_sprites = True

    def count_trainer_pics(self, pic_offset):
        return OffsetFinder().count_compressed_sheets(self.rom, pic_offset, 0x800)

    def trainer_pic(self, pic_offset, pal_offset, index):
        rom = self.rom
        pic = rom.read_offset(pic_offset + 8 * index)
        pal = rom.read_offset(pal_offset + 8 * index)
        if pic < 0 or pal < 0:
            return None
        img = gba_image(rom, gba_palette(rom, pal, True), pic, 64, 64)
        return img.scaled2() if self.scale_sprites else img

    def export_trainer_front_sprites(self, pic_offset, pal_offset):
        path = self.output_dir + "Graphics" + os.sep + "Trainers" + os.sep
        for n in range(self.count_trainer_pics(pic_offset)):
            img = self.trainer_pic(pic_offset, pal_offset, n)
            if img is None:
                break
            img.save(path + "trainer_" + str(n) + ".png")

    def find_trainer_class_names(self, offset):
        if offset <= 0:
            return []
        count = OffsetFinder().count_fixed_names(self.rom, offset, 13, 256)
        return [qt_trimmed(self.rom.read_fixed_text(offset + 13 * i, 13)) for i in range(count)]


# =====================================================================
# DataExporter (pokemon.txt, trainers.txt, trainer_types.txt)
# =====================================================================

MOVE_RENAMES = {"HIJUMPKICK": "HIGHJUMPKICK", "FAINTATTACK": "FEINTATTACK", "SMELLINGSALT": "SMELLINGSALTS",
                "VICEGRIP": "VISEGRIP"}
ITEM_RENAMES = {"PARLYZHEAL": "PARALYZEHEAL", "XDEFEND": "XDEFENSE", "XSPECIAL": "XSPATK", "ELIXER": "ELIXIR",
                "MAXELIXER": "MAXELIXIR", "STICK": "LEEK"}
_PBS_ID_RE = re.compile(r'^\[([A-Za-z0-9_]+)\]')
_PBS_SECTION_RE = re.compile(r'^\[(.+)\]\s*$')
# FRLG Pokédex categories in the order of gDexCategories = Essentials habitats
HABITATS = ["Grassland", "Forest", "WatersEdge", "Sea", "Cave", "Mountain", "RoughTerrain", "Urban", "Rare"]
# last national dex number of each generation
GENERATION_ENDS = [151, 251, 386, 493, 649, 721, 809, 905]

_TYPE_IDS = ["NORMAL", "FIGHTING", "FLYING", "POISON", "GROUND", "ROCK", "BUG", "GHOST", "STEEL", "QMARKS", "FIRE",
             "WATER", "GRASS", "ELECTRIC", "PSYCHIC", "ICE", "DRAGON", "DARK"]
PBS_HEADER = "# See the documentation on the wiki to learn how to edit this file."


def pbs_ids(path):
    ids = set()
    try:
        with open(path, 'rb') as f:
            for raw in f:
                m = _PBS_ID_RE.match(raw.decode('utf-8', 'replace'))
                if m:
                    ids.add(m.group(1))
    except OSError:
        pass
    return ids


def proper_case(name):
    if name != name.upper():
        return name
    result = []
    start = True
    for c in name:
        result.append(c if start else c.lower())
        start = not c.isalpha()
    return ''.join(result)


def parse_pbs(content):
    """returns (sections [(id, lines)], header)"""
    sections = []
    header = None
    pending = []
    for raw in content.split('\n'):
        line = raw[:-1] if raw.endswith('\r') else raw
        m = _PBS_SECTION_RE.match(line)
        if m:
            if not sections:
                # header: the comments before the first "#---" line
                k = 0
                while k < len(pending) and not pending[k].startswith("#---"):
                    k += 1
                header = pending[:k]
                pending = pending[k:]
            elif pending and not pending[0].startswith("#---"):
                sections[-1][1].append(pending.pop(0))
            sections.append((m.group(1), list(pending) + [line]))
            pending = []
        elif qt_trimmed(line).startswith('#') or qt_trimmed(line) == '':
            pending.append(line)
        elif sections:
            sections[-1][1].extend(pending)
            sections[-1][1].append(line)
            pending = []
        else:
            pending.append(line)
    if not sections:
        header = pending
    return sections, header


def pbs_text(text):
    """one line text for a PBS value ("#" starts a comment in PBS files)"""
    return qt_trimmed(' '.join(text.replace('#', '').split()))


def write_pbs(path, content, merge):
    sections, header = parse_pbs(content)
    if header is None:
        header = []
    if merge and os.path.exists(path):
        try:
            with open(path, 'rb') as f:
                existing = f.read().decode('utf-8', 'replace')
            if existing.startswith('﻿'):
                existing = existing[1:]
            old, old_header = parse_pbs(existing)
            if old_header is not None:
                header = old_header
            index = {}
            for i, s in enumerate(old):
                index[s[0]] = i
            for s in sections:
                if s[0] in index:
                    old[index[s[0]]] = s
                else:
                    index[s[0]] = len(old)
                    old.append(s)
            sections = old
        except OSError:
            pass
    out = []
    if not header or qt_trimmed(''.join(header)) == '':
        header = [PBS_HEADER]
    for h in header:
        if qt_trimmed(h) != '':
            out.append(h + "\n")
    for sid, lines in sections:
        if not any(l.startswith("#---") for l in lines):
            out.append("#-------------------------------\n")
        for l in lines:
            if qt_trimmed(l) != '':
                out.append(l + "\n")
    write_text(path, ''.join(out))


# =====================================================================
# Essentials compiled data (Data/*.dat) from PBS files
#
# Compiles encounters.txt, trainer_types.txt, trainers.txt and map_metadata.txt
# like the Essentials v21 compiler (Compiler.compile_* ) and writes the result
# with Ruby Marshal: a Hash id => GameData::X object.
# =====================================================================

class RSym(str):
    """Ruby Symbol"""
    __slots__ = ()


class RObj:
    """Ruby object: class name and instance variables in order"""
    __slots__ = ('cls', 'ivars')

    def __init__(self, cls, ivars):
        self.cls = cls
        self.ivars = ivars


class MarshalDumper:
    """Ruby Marshal 4.8 of None, bool, int, str, RSym, list/tuple (Array), dict (Hash) and RObj"""

    def __init__(self):
        self.buf = bytearray(b'\x04\x08')
        self.symbols = {}

    def long(self, n):
        if n == 0:
            self.buf.append(0)
        elif 0 < n < 123:
            self.buf.append(n + 5)
        elif -124 < n < 0:
            self.buf.append((n - 5) & 0xFF)
        else:
            out = bytearray()
            for i in range(1, 5):
                out.append(n & 0xFF)
                n >>= 8
                if n == 0:
                    self.buf.append(i)
                    break
                if n == -1:
                    self.buf.append(256 - i)
                    break
            self.buf += out

    def symbol(self, s):
        if s in self.symbols:
            self.buf.append(ord(';'))
            self.long(self.symbols[s])
        else:
            self.symbols[s] = len(self.symbols)
            b = s.encode('utf-8')
            self.buf.append(ord(':'))
            self.long(len(b))
            self.buf += b

    def dump(self, v):
        if v is None:
            self.buf.append(ord('0'))
        elif v is True:
            self.buf.append(ord('T'))
        elif v is False:
            self.buf.append(ord('F'))
        elif isinstance(v, int):
            self.buf.append(ord('i'))
            self.long(v)
        elif isinstance(v, RSym):
            self.symbol(str(v))
        elif isinstance(v, str):
            b = v.encode('utf-8')
            self.buf += b'I"'
            self.long(len(b))
            self.buf += b
            self.long(1)
            self.symbol("E")
            self.buf.append(ord('T'))
        elif isinstance(v, (list, tuple)):
            self.buf.append(ord('['))
            self.long(len(v))
            for x in v:
                self.dump(x)
        elif isinstance(v, dict):
            self.buf.append(ord('{'))
            self.long(len(v))
            for k, x in v.items():
                self.dump(k)
                self.dump(x)
        elif isinstance(v, RObj):
            self.buf.append(ord('o'))
            self.symbol(v.cls)
            self.long(len(v.ivars))
            for k, x in v.ivars:
                self.symbol("@" + k)
                self.dump(x)
        return self


def marshal_dump(value):
    return bytes(MarshalDumper().dump(value).buf)


class PBSCompileError(Exception):
    pass


_RB_SPACE = ' \t\r\n\f\v'
_PBS_COMMENT_RE = re.compile(r'[ \t\r\n\f\v]*#.*')
_PBS_PROPERTY_RE = re.compile(r'^[ \t\r\n\f\v]*(\w+)[ \t\r\n\f\v]*=[ \t\r\n\f\v]*(.*)$', re.ASCII)
_PBS_SECTION_LINE_RE = re.compile(r'^[ \t\r\n\f\v]*\[[ \t\r\n\f\v]*(.*)[ \t\r\n\f\v]*\][ \t\r\n\f\v]*$')
_PBS_SECTION_LINE_RE1 = re.compile(r'^[ \t\r\n\f\v]*\[[ \t\r\n\f\v]*(.+)[ \t\r\n\f\v]*\][ \t\r\n\f\v]*$')
_PBS_MAP_LINE_RE = re.compile(r'^\[[ \t\r\n\f\v]*(.+)[ \t\r\n\f\v]*\]$')
_PBS_NAME_RE = re.compile(r'^(?![0-9])\w+$', re.ASCII)
_PBS_STAT_IDS = (("HP", 0), ("ATTACK", 1), ("DEFENSE", 2), ("SPECIAL_ATTACK", 4), ("SPECIAL_DEFENSE", 5),
                 ("SPEED", 3))  # GameData::Stat.each_main with pbs_order
_ENCOUNTER_TRIGGER_CHANCES = {}
for _t, _c in (("Land", 21), ("Cave", 5), ("Water", 2)):
    for _s in ("", "Day", "Night", "Morning", "Afternoon", "Evening"):
        _ENCOUNTER_TRIGGER_CHANCES[_t + _s] = _c
_ENCOUNTER_TRIGGER_CHANCES.update({"PokeRadar": 20, "OldRod": 0, "GoodRod": 0, "SuperRod": 0, "RockSmash": 50,
                                   "HeadbuttLow": 0, "HeadbuttHigh": 0, "BugContest": 21})
_GENDER_TRAINER_TYPE = {"Male": 0, "male": 0, "M": 0, "m": 0, "0": 0, "Female": 1, "female": 1, "F": 1, "f": 1,
                        "1": 1, "Unknown": 2, "unknown": 2, "Other": 2, "other": 2, "Mixed": 2, "mixed": 2,
                        "X": 2, "x": 2, "2": 2}
_GENDER_POKEMON = {"M": 0, "m": 0, "Male": 0, "male": 0, "0": 0, "F": 1, "f": 1, "Female": 1, "female": 1, "1": 1}

# [hash key, schema, enumeration] like GameData::X::SCHEMA (a string enumeration is a GameData class)
TRAINER_TYPE_SCHEMA = [
    ("SectionName", "id", "m", None), ("Name", "real_name", "s", None),
    ("Gender", "gender", "e", _GENDER_TRAINER_TYPE), ("BaseMoney", "base_money", "u", None),
    ("SkillLevel", "skill_level", "u", None), ("Flags", "flags", "*s", None),
    ("IntroBGM", "intro_BGM", "s", None), ("BattleBGM", "battle_BGM", "s", None),
    ("VictoryBGM", "victory_BGM", "s", None)]
TRAINER_SCHEMA = {"SectionName": ("id", "esU", "TrainerType"), "Items": ("items", "*e", "Item"),
                  "LoseText": ("real_lose_text", "q", None), "Pokemon": ("pokemon", "ev", "Species")}
TRAINER_SUB_SCHEMA = {
    "Form": ("form", "u", None), "Name": ("real_name", "s", None), "Moves": ("moves", "*e", "Move"),
    "Ability": ("ability", "e", "Ability"), "AbilityIndex": ("ability_index", "u", None),
    "Item": ("item", "e", "Item"), "Gender": ("gender", "e", _GENDER_POKEMON), "Nature": ("nature", "e", "Nature"),
    "IV": ("iv", "uUUUUU", None), "EV": ("ev", "uUUUUU", None), "Happiness": ("happiness", "u", None),
    "Shiny": ("shininess", "b", None), "SuperShiny": ("super_shininess", "b", None),
    "Shadow": ("shadowness", "b", None), "Ball": ("poke_ball", "e", "Item")}
MAP_METADATA_SCHEMA = [
    ("SectionName", "id", "u", None), ("Name", "real_name", "s", None), ("Outdoor", "outdoor_map", "b", None),
    ("ShowArea", "announce_location", "b", None), ("Bicycle", "can_bicycle", "b", None),
    ("BicycleAlways", "always_bicycle", "b", None), ("HealingSpot", "teleport_destination", "vuu", None),
    ("Weather", "weather", "eu", "Weather"), ("MapPosition", "town_map_position", "uuu", None),
    ("DiveMap", "dive_map_id", "v", None), ("DarkMap", "dark_map", "b", None),
    ("SafariMap", "safari_map", "b", None), ("SnapEdges", "snap_edges", "b", None),
    ("StillReflections", "still_reflections", "b", None), ("Dungeon", "random_dungeon", "b", None),
    ("BattleBack", "battle_background", "s", None), ("WildBattleBGM", "wild_battle_BGM", "s", None),
    ("TrainerBattleBGM", "trainer_battle_BGM", "s", None), ("WildVictoryBGM", "wild_victory_BGM", "s", None),
    ("TrainerVictoryBGM", "trainer_victory_BGM", "s", None), ("WildCaptureME", "wild_capture_ME", "s", None),
    ("MapSize", "town_map_size", "us", None), ("Environment", "battle_environment", "e", "Environment"),
    ("Flags", "flags", "*s", None)]


def _rb_strip(s):
    return s.strip(_RB_SPACE + '\0') if s else s


def _rb_to_i(s):
    m = re.match(r'[ \t\r\n\f\v]*([-+]?\d+)', s or '')
    return int(m.group(1)) if m else 0


def _rb_split_comma(s):
    """Ruby String#split(","): trailing empty fields are removed"""
    values = s.split(',')
    while values and values[-1] == '':
        values.pop()
    return values


def pbs_prepline(line):
    m = _PBS_COMMENT_RE.search(line)
    if m:
        line = line[:m.start()] + line[m.end():]
    return line.strip(_RB_SPACE)


def pbs_file_lines(path):
    """lines of a PBS file like IO#each_line (BOM removed)"""
    with open(path, 'rb') as f:
        data = f.read()
    if data.startswith(b'\xef\xbb\xbf'):
        data = data[3:]
    text = data.decode('utf-8', 'replace')
    lines = text.split('\n')
    if lines and lines[-1] == '':
        lines.pop()
    return [l + '\n' for l in lines]


def pbs_prepped_lines(path):
    """Compiler.pbCompilerEachPreppedLine"""
    for line in pbs_file_lines(path):
        line = pbs_prepline(line)
        if not line.startswith('#') and line.strip(_RB_SPACE) != '':
            yield line


def split_csv_line(string):
    """Compiler.split_csv_line"""
    values = _rb_split_comma(string)
    for i in range(len(values)):
        value = values[i]
        if not value:
            continue
        quote_count = value.count('"')
        if quote_count != 0:
            for j in range(i, len(values) - 1):
                quote_count = values[i].count('"')
                if quote_count == 2 and value.startswith('\\"') and values[i].endswith('\\"'):
                    values[i] = values[i][2:-2]
                    break
                elif quote_count % 2 == 0:
                    break
                values[i] += "," + (values[j + 1] or '')
                values[j + 1] = None
            if quote_count != 2:
                if value.count('"') == 2 and value.startswith('\\"') and value.endswith('\\"'):
                    values[i] = values[i][2:-2]
        values[i] = _rb_strip(values[i])
    return [v for v in values if v is not None]


def _cast_csv_value(value, sche, enumer):
    t = sche.lower()
    if t in ('i', 'u', 'v'):
        if value is None or not re.match(r'^-?\d+$' if t == 'i' else r'^\d+$', value):
            raise PBSCompileError("Field %s is not an integer" % value)
        if t == 'v' and int(value) == 0:
            raise PBSCompileError("Field '%s' must be greater than 0" % value)
        return int(value)
    if t == 'b':
        if value is not None and re.match(r'^(?:1|TRUE|YES|Y)$', value, re.I):
            return True
        if value is not None and re.match(r'^(?:0|FALSE|NO|N)$', value, re.I):
            return False
        raise PBSCompileError("Field %s is not a Boolean value" % value)
    if t == 'm':
        if value is None or not _PBS_NAME_RE.match(value):
            raise PBSCompileError("Field '%s' must contain only letters, digits and underscores" % value)
        return RSym(value)
    if t == 'e':
        if isinstance(enumer, dict):
            if value not in enumer:
                raise PBSCompileError("Undefined value %s" % value)
            return enumer[value]
        if not value:
            raise PBSCompileError("Undefined value in %s" % enumer)
        return RSym(value)
    return value  # s, q


def get_csv_record(rec, schema, enumer=None):
    """Compiler.get_csv_record, schema like "esU", "*e" or "^uus", enumer is used for every field"""
    ret = []
    repeat = schema.startswith('*')
    start = 1 if schema[:1] in ('*', '^') else 0
    schema_length = len(schema) - 1 if schema.startswith('^') else len(schema)
    subarrays = repeat and len(schema) - start > 1
    values = split_csv_line(rec)
    idx = -1
    while True:
        record = []
        for i in range(start, len(schema)):
            idx += 1
            sche = schema[i]
            v = values[idx] if idx < len(values) else None
            if sche.isupper() and not v:
                record.append(None)
                continue
            if sche.lower() == 'q':
                record.append(rec)
                idx = len(values)
                break
            record.append(_cast_csv_value(v, sche, enumer))
        if record:
            if subarrays:
                ret.append(record)
            else:
                ret.extend(record)
        if not repeat or idx >= len(values) - 1:
            break
    return ret[0] if (not repeat and schema_length == 1) else ret


def pbs_each_file_section(path, multi=()):
    """Compiler.pbEachFileSection: yields (properties, section name), the keys in multi can be repeated"""
    section = None
    have = False
    props = {}
    for raw in pbs_file_lines(path):
        if raw.startswith('#') or raw.strip(_RB_SPACE) == '':
            continue
        line = pbs_prepline(raw)
        m = _PBS_SECTION_LINE_RE.match(line)
        if m:
            if section:
                yield props, section
            section = m.group(1)
            have = True
            props = {}
        else:
            if not have:
                raise PBSCompileError("Expected a section at the beginning of the file")
            m = _PBS_PROPERTY_RE.match(line)
            if not m:
                raise PBSCompileError("Bad line syntax (expected syntax like XXX=YYY): " + line)
            if m.group(1) in multi:
                props.setdefault(m.group(1), []).append(m.group(2).rstrip(_RB_SPACE))
            else:
                props[m.group(1)] = m.group(2).rstrip(_RB_SPACE)
    if section:
        yield props, section


def _pbs_suffix(path, base):
    return os.path.basename(path)[:-4][len(base) + 1:]


def _compile_generic(paths, base, schema, cls, defaults):
    data = {}
    multi = [key for key, _, sche, _ in schema if sche.startswith('^')]
    for path in paths:
        for props, section in pbs_each_file_section(path, multi):
            h = {"id": RSym(section), "pbs_file_suffix": _pbs_suffix(path, base)}
            for key, name, sche, enumer in schema:
                if key == "SectionName":
                    h[name] = get_csv_record(section, sche, enumer)
                    continue
                if key not in props:
                    continue
                if key in multi:
                    values = [get_csv_record(v, sche, enumer) for v in props[key]]
                    h[name] = [v for v in values if not (isinstance(v, list) and not v) and v is not None]
                    continue
                value = get_csv_record(props[key], sche, enumer)
                h[name] = None if isinstance(value, list) and not value else value
            if h["id"] in data:
                raise PBSCompileError("Section name '%s' is used twice" % h["id"])
            ivars = []
            for name, default in defaults:
                v = h.get(name)
                if v is None:
                    v = default(ivars) if callable(default) else default
                ivars.append((name, v))
            data[h["id"]] = RObj(cls, ivars)
    return data


def compile_trainer_types(paths):
    return _compile_generic(paths, "trainer_types", TRAINER_TYPE_SCHEMA, "GameData::TrainerType", [
        ("id", None), ("real_name", "Unnamed"), ("gender", 2), ("base_money", 30),
        ("skill_level", lambda ivars: ivars[3][1]), ("flags", []), ("intro_BGM", None), ("battle_BGM", None),
        ("victory_BGM", None), ("pbs_file_suffix", "")])


TOWN_MAP_SCHEMA = [("SectionName", "id", "u", None), ("Name", "real_name", "s", None),
                   ("Filename", "filename", "s", None), ("Point", "point", "^uusSUUUU", None),
                   ("Flags", "flags", "*s", None)]


def compile_town_map(paths):
    return _compile_generic(paths, "town_map", TOWN_MAP_SCHEMA, "GameData::TownMap", [
        ("id", None), ("real_name", "???"), ("filename", None), ("point", []), ("flags", []),
        ("pbs_file_suffix", "")])


BERRY_PLANT_SCHEMA = [("SectionName", "id", "m", None), ("HoursPerStage", "hours_per_stage", "v", None),
                      ("DryingPerHour", "drying_per_hour", "u", None), ("Yield", "yield", "uv", None)]


def compile_berry_plants(paths):
    data = _compile_generic(paths, "berry_plants", BERRY_PLANT_SCHEMA, "GameData::BerryPlant", [
        ("id", None), ("hours_per_stage", 3), ("drying_per_hour", 15), ("yield", lambda ivars: [2, 5]),
        ("pbs_file_suffix", "")])
    for obj in data.values():
        y = obj.ivars[3][1]
        if y[1] < y[0]:
            y.reverse()
    return data


def compile_map_metadata(paths):
    data = _compile_generic(paths, "map_metadata", MAP_METADATA_SCHEMA, "GameData::MapMetadata",
                            [(name, None) for _, name, _, _ in MAP_METADATA_SCHEMA] + [("pbs_file_suffix", "")])
    for obj in data.values():
        obj.ivars[-2] = ("flags", obj.ivars[-2][1] or [])
        obj.ivars[-1] = ("pbs_file_suffix", obj.ivars[-1][1] or "")
        if not obj.ivars[1][1]:
            # Essentials takes the name from MapInfos.rxdata, it is empty as well (same names as map_metadata.txt)
            obj.ivars[1] = ("real_name", "")
    return data


def _finish_encounter(data, enc):
    for slots in enc["types"].values():
        for i in range(len(slots)):
            if slots[i] is None:
                continue
            for j in range(len(slots)):
                o = slots[j]
                if i == j or o is None or slots[i] is None:
                    continue
                if slots[i][1] != o[1] or slots[i][2] != o[2] or slots[i][3] != o[3]:
                    continue
                slots[i][0] += o[0]
                slots[j] = None
        slots[:] = [s for s in slots if s is not None]
        slots.sort(key=lambda s: (-s[0], str(s[1])))
    data[enc["id"]] = RObj("GameData::Encounter", [
        ("id", enc["id"]), ("map", enc["map"]), ("version", enc["version"]), ("step_chances", enc["step_chances"]),
        ("types", enc["types"]), ("pbs_file_suffix", enc["suffix"])])


def compile_encounters(paths):
    """Compiler.compile_encounters"""
    data = {}
    for path in paths:
        enc = None
        current = None
        for line in pbs_prepped_lines(path):
            m = _PBS_MAP_LINE_RE.match(line)
            if current and re.match(r'^\d+,', line):
                if len(_rb_split_comma(line)) < 3:
                    raise PBSCompileError("Expected a species entry line, got " + line)
                values = get_csv_record(line, "vevV", "Species")
                if values[3] is None:
                    values[3] = values[2]
                if values[2] > 100 or values[3] > 100 or values[2] > values[3]:
                    raise PBSCompileError("Invalid levels: " + line)
                enc["types"][current].append(values)
            elif m:
                if enc:
                    _finish_encounter(data, enc)
                values = [_rb_to_i(_rb_strip(v)) for v in _rb_split_comma(m.group(1))]
                if len(values) < 2:
                    values.append(0)
                key = RSym("%d_%d" % (values[0], values[1]))
                if key in data:
                    raise PBSCompileError("Encounters for map '%d' are defined twice" % values[0])
                enc = {"id": key, "map": values[0], "version": values[1], "step_chances": {}, "types": {},
                       "suffix": _pbs_suffix(path, "encounters")}
                current = None
            elif enc is None:
                raise PBSCompileError("Expected a map number, got " + line)
            else:
                values = [_rb_strip(v) for v in _rb_split_comma(line)]
                current = RSym(values[0]) if values and values[0] else None
                if current is None or current not in _ENCOUNTER_TRIGGER_CHANCES:
                    raise PBSCompileError("Undefined encounter type " + line)
                if len(values) > 1 and values[1]:
                    enc["step_chances"][current] = _rb_to_i(values[1])
                elif current not in enc["step_chances"]:
                    enc["step_chances"][current] = _ENCOUNTER_TRIGGER_CHANCES[current]
                enc["types"][current] = []
        if enc:
            _finish_encounter(data, enc)
    return data


def _finish_trainer(data, t):
    tid = t["id"]
    if tid[2] is None:
        tid[2] = 0
    if not t["pokemon"]:
        raise PBSCompileError("Trainer with ID %s has no Pokemon" % tid)
    for pkmn in t["pokemon"]:
        if pkmn["level"] > 100:
            raise PBSCompileError("Invalid Pokemon level %d" % pkmn["level"])
        if pkmn.get("real_name") and len(pkmn["real_name"]) > 10:
            raise PBSCompileError("Invalid Pokemon nickname " + pkmn["real_name"])
        if pkmn.get("moves"):
            moves = []
            for mv in pkmn["moves"]:
                if mv not in moves:
                    moves.append(mv)
            pkmn["moves"] = moves
        for key, limit in (("iv", 31), ("ev", 252)):
            if pkmn.get(key):
                values = pkmn[key]
                stats = {}
                for stat, order in _PBS_STAT_IDS:
                    v = values[order] if values[order] is not None else values[0]
                    if v > limit:
                        raise PBSCompileError("Invalid %s: %d" % (key.upper(), v))
                    stats[RSym(stat)] = v
                if key == "ev" and sum(stats.values()) > 510:
                    raise PBSCompileError("Invalid EV set")
                pkmn[key] = stats
        if pkmn.get("happiness") is not None and pkmn["happiness"] > 255:
            raise PBSCompileError("Bad happiness: %d" % pkmn["happiness"])
    key = tuple(tid)
    data[key] = RObj("GameData::Trainer", [
        ("id", list(tid)), ("trainer_type", tid[0]), ("real_name", tid[1]), ("version", tid[2]),
        ("items", t.get("items") or []), ("real_lose_text", t.get("real_lose_text") or "..."),
        ("pokemon", [{RSym(k): v for k, v in p.items()} for p in t["pokemon"]]), ("pbs_file_suffix", t["suffix"])])


def compile_trainers(paths):
    """Compiler.compile_trainers"""
    data = {}
    for path in paths:
        t = None
        pkmn = None
        for line in pbs_prepped_lines(path):
            m = _PBS_SECTION_LINE_RE1.match(line)
            if m:
                if t:
                    _finish_trainer(data, t)
                _, sche, enumer = TRAINER_SCHEMA["SectionName"]
                t = {"suffix": _pbs_suffix(path, "trainers"), "id": get_csv_record(m.group(1), sche, enumer),
                     "pokemon": []}
                pkmn = None
                continue
            m = _PBS_PROPERTY_RE.match(line)
            if not m:
                continue
            if t is None:
                raise PBSCompileError("Expected a section at the beginning of the file")
            key = m.group(1)
            if key in TRAINER_SCHEMA:
                name, sche, enumer = TRAINER_SCHEMA[key]
                value = get_csv_record(m.group(2), sche, enumer)
                if key == "Pokemon":
                    pkmn = {"species": value[0], "level": value[1]}
                    t["pokemon"].append(pkmn)
                else:
                    t[name] = value
            elif key in TRAINER_SUB_SCHEMA:
                if pkmn is None:
                    raise PBSCompileError("Pokemon hasn't been defined yet")
                name, sche, enumer = TRAINER_SUB_SCHEMA[key]
                pkmn[name] = get_csv_record(m.group(2), sche, enumer)
        if t:
            _finish_trainer(data, t)
    return data


DAT_COMPILERS = {"town_map": compile_town_map, "encounters": compile_encounters, "trainer_types": compile_trainer_types,
                 "trainers": compile_trainers, "map_metadata": compile_map_metadata,
                 "berry_plants": compile_berry_plants}


def pbs_files_of(pbs_dir, base):
    """PBS/<base>.txt and PBS/<base>_*.txt like Compiler.get_all_pbs_files_to_compile"""
    try:
        names = sorted(os.listdir(pbs_dir))
    except OSError:
        return []
    return [os.path.join(pbs_dir, n) for n in names
            if n.endswith('.txt') and (n[:-4] == base or n.startswith(base + '_'))]


def compile_pbs_to_dat(pbs_dir, data_dir, base):
    """compiles PBS/<base>*.txt into Data/<base>.dat, returns the number of entries or an error text.
    The .dat gets the modification time of the newest PBS file, so Essentials in debug mode still compiles
    the PBS files itself (it compiles if a PBS file is not older than the newest .dat)."""
    paths = pbs_files_of(pbs_dir, base)
    if not paths:
        return 0
    try:
        data = DAT_COMPILERS[base](paths)
    except (PBSCompileError, OSError, IndexError, TypeError, ValueError) as e:
        return "%s.dat not written: %s" % (base, e)
    mkpath(data_dir)
    target = os.path.join(data_dir, base + ".dat")
    if not write_file(target, marshal_dump(data)):
        return "%s.dat not written" % base
    try:
        t = max(os.stat(p).st_mtime for p in paths)
        os.utime(target, (t, t))
    except OSError:
        pass
    return len(data)


class DataExporter:
    def __init__(self, rom, analysis):
        self.rom = rom
        self.analysis = analysis
        f = OffsetFinder()
        self.species = RomAnalysis.species_internal_names(rom, analysis.species_names, analysis.species_count)
        self.items = self.read_names(analysis.items, 0x2C, analysis.item_count, ITEM_RENAMES)
        move_names = f.find_move_name_offset(rom)
        self.move_count = f.count_fixed_names(rom, move_names, 13, 2048) + 1
        self.moves = self.read_names(move_names, 13, self.move_count, MOVE_RENAMES)
        ability_names = rom.read_offset(0x1C0)
        if f.count_fixed_names(rom, ability_names, 13, 512) < 20:
            ability_names = -1
        self.abilities = self.read_names(ability_names, 13, f.count_fixed_names(rom, ability_names, 13, 512), {})
        class_names = [qt_trimmed(rom.read_fixed_text(analysis.trainer_class_names + 13 * i, 13))
                       for i in range(analysis.trainer_class_count)]
        self.trainer_types = essentials_internal_names(class_names)
        self.trainer_type_names = class_names
        self.learnset_format = 0
        self.rom_type_ids = []

    def read_names(self, offset, field_len, count, renames):
        if offset < 0:
            return []
        names = [qt_trimmed(self.rom.read_fixed_text(offset + field_len * i, min(field_len, 14))) for i in range(count)]
        ids = [renames.get(i, i) for i in essentials_internal_names(names)]
        if ids:
            ids[0] = ""
        return ids

    @staticmethod
    def type_id(t):
        if 0 <= t < 18:
            return _TYPE_IDS[t]
        return "TYPE%d" % t

    def type_id_rom(self, t):
        if t < 18:
            return self.type_id(t)
        if not self.rom_type_ids:
            table = self.find_type_names(max(19, t + 1))
            names = []
            i = 0
            while table >= 0 and i < 64:
                names.append(qt_trimmed(self.rom.read_fixed_text(table + 7 * i, 7)))
                i += 1
            self.rom_type_ids = essentials_internal_names(names)
            if not self.rom_type_ids:
                self.rom_type_ids = [""]
        if t < len(self.rom_type_ids) and self.rom_type_ids[t] != '':
            return self.rom_type_ids[t]
        return self.type_id(t)

    def find_type_names(self, needed):
        rom = self.rom
        f = OffsetFinder()
        best = -1
        best_n = 1 << 30
        min_pos = 0
        for p in rom.fixed_name_positions(7):
            if p % 4 or p < min_pos:
                continue
            if not (p + 7 * needed < rom.n):
                break
            n = f.count_fixed_names(rom, p, 7, 64)
            if n >= needed and n < best_n and f.count_fixed_names(rom, p - 7, 7, 1) == 0:
                best_n = n
                best = p
            if n > 0:
                min_pos = p + 4 * ((7 * n) // 4) + 4
        return best

    def find_type_chart(self):
        rom = self.rom
        p = 0
        while p + 300 < rom.n:
            n = 0
            ok = True
            while ok and n < 1000:
                a, d, m = rom.read8(p + 3 * n), rom.read8(p + 3 * n + 1), rom.read8(p + 3 * n + 2)
                if a == 0xFF:
                    break
                if a == 0xFE:
                    n += 1
                    continue
                if a >= 64 or d >= 64 or m not in (0, 5, 20):
                    ok = False
                else:
                    n += 1
            if ok and n >= 50:
                return p
            p += 4
        return -1

    def type_section(self, t, chart):
        rom = self.rom
        weak, resist, immune = [], [], []
        n = 0
        while chart >= 0 and n < 1000:
            a, d, m = rom.read8(chart + 3 * n), rom.read8(chart + 3 * n + 1), rom.read8(chart + 3 * n + 2)
            if a == 0xFF:
                break
            n += 1
            if a == 0xFE or d != t:
                continue
            i = self.type_id_rom(a)
            if m == 20:
                weak.append(i)
            elif m == 5:
                resist.append(i)
            elif m == 0:
                immune.append(i)
        table = self.find_type_names(max(19, t + 1))
        name = proper_case(qt_trimmed(rom.read_fixed_text(table + 7 * t, 7))) if table >= 0 else self.type_id_rom(t)
        l = ["#-------------------------------", "[" + self.type_id_rom(t) + "]", "Name = " + name,
             "IconPosition = " + str(t), "IsSpecialType = %s" % ("true" if t > 9 else "false")]
        if weak:
            l.append("Weaknesses = " + ",".join(weak))
        if resist:
            l.append("Resistances = " + ",".join(resist))
        if immune:
            l.append("Immunities = " + ",".join(immune))
        return "\n".join(l) + "\n"

    # ---- tables ----

    def valid_species_info(self, e):
        rom = self.rom
        if not any(rom.read8(e + i) for i in range(0x1C)):
            return True
        if rom.read8(e) == 0:
            return False
        if rom.read8(e + 6) > 31 or rom.read8(e + 7) > 31:
            return False
        if rom.read8(e + 0x13) > 5:
            return False
        if rom.read8(e + 0x14) > 15 or rom.read8(e + 0x15) > 15:
            return False
        if (rom.read8(e + 0x19) & 0x7F) > 15:
            return False
        return True

    def count_species_info(self, offset):
        n = 1
        if offset < 0:
            return 0
        while n < 4096 and self.valid_species_info(offset + 0x1C * n):
            n += 1
        return n

    def find_species_info(self):
        rom = self.rom
        species_count = self.analysis.species_count
        offset = rom.read_offset(0x1BC)
        if self.count_species_info(offset) >= species_count * 9 // 10:
            return offset
        best = -1
        best_n = 0
        p = 0
        while p + 0x1C * 3 < rom.n:
            if rom.read8(p + 0x1C) != 0 and self.valid_species_info(p + 0x1C) and self.valid_species_info(p + 0x38):
                n = self.count_species_info(p)
                if n > best_n:
                    best_n = n
                    best = p
            p += 4
        return best if best_n >= species_count * 9 // 10 else -1

    def valid_learnset(self, offset, fmt):
        rom = self.rom
        if offset < 0:
            return False
        if fmt == 0:
            if offset & 1:
                return False
            for i in range(64):
                v = rom.read16(offset + 2 * i)
                if v == 0xFFFF:
                    return True
                level, move = v >> 9, v & 0x1FF
                if level == 0 or level > 100 or move == 0 or move >= self.move_count:
                    return False
            return False
        for i in range(64):
            level = rom.read8(offset + 3 * i)
            if level in (0xFE, 0xFF):
                return True
            move = rom.read16(offset + 3 * i + 1)
            if level > 100 or move == 0 or move >= self.move_count:
                return False
        return False

    def learnset(self, offset):
        return self.learnset_at(offset, self.learnset_format)

    def learnset_at(self, offset, fmt):
        rom = self.rom
        lst = []
        i = 0
        while offset >= 0 and i < 64:
            if fmt == 0:
                v = rom.read16(offset + 2 * i)
                if v == 0xFFFF:
                    break
                lst.append((v >> 9, v & 0x1FF))
            else:
                level = rom.read8(offset + 3 * i)
                if level in (0xFE, 0xFF):
                    break
                lst.append((level, rom.read16(offset + 3 * i + 1)))
            i += 1
        return lst

    def find_learnsets(self):
        rom = self.rom
        species_count = self.analysis.species_count
        needed = species_count * 9 // 10
        for fmt in (0, 1):
            cache = {}

            def state(pos):
                t = rom.read_offset(pos)
                if t < 0:
                    return 0
                v = cache.get(t)
                if v is None:
                    v = 0 if not self.valid_learnset(t, fmt) else (1 if not self.learnset_at(t, fmt) else 2)
                    cache[t] = v
                return v
            min_pos = 0
            for p, _ in rom.pointer_list():
                if p < min_pos:
                    continue
                if not (p + 4 * needed < rom.n):
                    break
                if state(p) == 0 or (p >= 4 and state(p - 4) != 0):
                    continue
                n = 0
                filled = 0
                first_filled = -1
                while n < 4096:
                    v = state(p + 4 * n)
                    if v == 0:
                        break
                    if v == 2:
                        filled += 1
                        if first_filled < 0:
                            first_filled = n
                    n += 1
                if n >= needed and filled >= species_count // 2:
                    self.learnset_format = fmt
                    start = 0 if first_filled <= 1 else first_filled - 1
                    if first_filled == 1 and n > species_count:
                        start = 1
                    return p + 4 * start
                min_pos = p + 4 * max(0, n - 1) + 4
        return -1

    def find_evolutions(self):
        """returns (offset, stride)"""
        rom = self.rom
        d = rom.d
        species_count = self.analysis.species_count
        for s in (8, 6):
            row = 5 * s

            def valid_evo(e):
                method, target = rom.read16(e), rom.read16(e + 4)
                used = method != 0
                if method == 0:
                    return rom.read16(e + 2) == 0 and target == 0, used
                return method <= 31 and 0 < target < species_count, used

            # candidates: p (even) with row zero bytes at p, followed by
            # data within the next 10 rows (some of the first species evolve)
            limit = rom.n - row * species_count
            zero_runs = re.compile(b'\x00{%d,}' % row)
            for m in zero_runs.finditer(d):
                a, b = m.start(), m.end()
                first = max(a, b - 11 * row)
                first += first & 1
                for p in range(first, b - row + 1, 2):
                    if p >= limit:
                        break
                    early = 0
                    for sp in range(1, 11):
                        ok, used = valid_evo(p + row * sp)
                        if ok and used:
                            early += 1
                    if early < 3:
                        continue
                    ok = True
                    used_count = 0
                    i = 0
                    while i < species_count * 5 and ok:
                        v, used = valid_evo(p + s * i)
                        if not v:
                            ok = False
                        if used:
                            used_count += 1
                        i += 1
                    if ok and used_count >= 50:
                        return p, s
                if a >= limit:
                    break
        return -1, 8

    def find_national_dex_table(self):
        rom = self.rom
        ident = b''.join(struct.pack('<H', i + 1) for i in range(30))
        p = rom.d.find(ident)
        while p >= 0:
            if p + 64 >= rom.n:
                break
            if p % 2 == 0:
                return p
            p = rom.d.find(ident, p + 1)
        return -1

    def count_dex_entries(self, offset, stride):
        rom = self.rom
        n = 0
        if offset < 0:
            return 0
        while n < 2048:
            e = offset + stride * n
            if not rom.is_text(e, 1, 11):
                break
            desc = rom.read_offset(e + 0x10)
            if desc < 0 or not rom.is_text(desc, 1, 400, True):
                break
            if rom.read16(e + 0x0C) > 2000:
                break
            n += 1
        return n

    def find_dex_entries(self):
        """returns (offset, stride)"""
        rom = self.rom
        best, best_n, best_stride = -1, 0, 0x24
        for st in (0x24, 0x20):
            min_pos = 0
            for q, _ in rom.pointer_list():
                p = q - 0x10
                if p < 0 or p < min_pos:
                    continue
                if not (p + st * 4 < rom.n):
                    break
                if not rom.is_text(p, 1, 11):
                    continue
                if p >= st and self.count_dex_entries(p - st, st) > 0:
                    continue
                n = self.count_dex_entries(p, st)
                if n > best_n:
                    best, best_n, best_stride = p, n, st
                if n > 0:
                    min_pos = p + st * (n - 1) + 4
        return (best if best_n >= 100 else -1), best_stride

    def valid_trainer(self, e):
        """returns (valid, has_party)"""
        rom = self.rom
        a = self.analysis
        if rom.read8(e) > 3:
            return False, False
        if rom.read8(e + 1) >= max(1, a.trainer_class_count) + 8:
            return False, False
        if rom.read8(e + 3) >= max(1, a.trainer_pic_count) + 8:
            return False, False
        if rom.read8(e + 0x18) > 1:
            return False, False
        size = rom.read8(e + 0x20)
        if size > 6:
            return False, False
        if size == 0:
            return (rom.is_null(e + 0x24) or rom.read_offset(e + 0x24) >= 0), False
        party = rom.read_offset(e + 0x24)
        if party < 0:
            return False, False
        species, level = rom.read16(party + 4), rom.read8(party + 2)
        if species == 0 or species >= a.species_count or level == 0:
            return False, False
        return True, True

    def count_trainers(self, offset):
        """returns (count, with_party)"""
        n = 0
        parties = 0
        if offset < 0:
            return 0, 0
        while n < 4096:
            v, party = self.valid_trainer(offset + 0x28 * n)
            if not v:
                break
            if party:
                parties += 1
            n += 1
        return n, parties

    def trainer_battle_ids(self):
        """trainer id -> (trainer type, name, version) like in trainers.txt (None: no battle)"""
        rom = self.rom
        table = self.find_trainers()
        count, _ = self.count_trainers(table)
        ids = [None] * max(count, 0)
        versions = {}
        for i in range(1, count if table >= 0 else 0):
            e = table + 0x28 * i
            c = rom.read8(e + 1)
            if rom.read8(e + 0x20) == 0 or rom.read_offset(e + 0x24) < 0 or c >= len(self.trainer_types) \
                    or self.trainer_types[c] == '':
                continue
            name = proper_case(qt_trimmed(rom.read_fixed_text(e + 4, 12)))
            if not name:
                name = "Trainer"
            name = name.replace(",", " ")
            key = self.trainer_types[c] + "," + name
            version = versions.get(key, 0)
            versions[key] = version + 1
            ids[i] = (self.trainer_types[c], name, version)
        return ids

    def find_trainers(self):
        a = self.analysis
        key = ('trainers', a.trainer_class_count, a.trainer_pic_count, a.species_count)
        return _cached(self.rom, key, self._find_trainers)

    def _find_trainers(self):
        rom = self.rom
        best = -1
        best_parties = 0
        min_pos = 0
        for q, _ in rom.pointer_list():
            p = q - 0x4C
            if p < 0 or p < min_pos:
                continue
            if not (p + 0x28 * 4 < rom.n):
                break
            v, party = self.valid_trainer(p + 0x28)
            if not v or not party:
                continue
            v, party = self.valid_trainer(p)
            if not v:
                continue
            if party and p >= 0x28 and self.valid_trainer(p - 0x28)[0]:
                continue
            n, parties = self.count_trainers(p)
            if parties > best_parties:
                best_parties = parties
                best = p
            if n > 1:
                min_pos = p + 0x28 * (n - 1) + 4
        return best if best_parties >= 30 else -1

    def find_trainer_money(self):
        rom = self.rom
        cc = self.analysis.trainer_class_count
        best = -1
        best_n = 0
        hi = min(cc + 8 - 1, 0xFE)
        if hi < 0:
            return -1
        pattern = re.compile(b'(?=[\x00-' + re.escape(bytes([hi])) + b'][\x01-\xff]\x00\x00)')
        min_pos = 0
        for m in pattern.finditer(rom.d):
            p = m.start()
            if p % 4 or p < min_pos:
                continue
            if not (p + 64 < rom.n):
                break
            n = 0
            seen = set()
            while n < 256:
                e = p + 4 * n
                c, v = rom.read8(e), rom.read8(e + 1)
                if c == 0xFF:
                    break
                if v == 0 or rom.read16(e + 2) != 0 or c >= cc + 8 or c in seen:
                    n = -1
                    break
                seen.add(c)
                n += 1
            if n > best_n:
                best_n = n
                best = p
            if n > 0:
                min_pos = p + 4 * n + 4
        return best if best_n >= 10 else -1

    def trainer_type_pics(self):
        rom = self.rom
        result = {}
        table = self.find_trainers()
        count, _ = self.count_trainers(table)
        votes = {}
        for i in range(1, count):
            c = rom.read8(table + 0x28 * i + 1)
            pic = rom.read8(table + 0x28 * i + 3)
            v = votes.setdefault(c, {})
            v[pic] = v.get(pic, 0) + 1
        for c in sorted(votes):
            if c >= len(self.trainer_types) or self.trainer_types[c] == '':
                continue
            best, best_n = -1, 0
            for pic in sorted(votes[c]):
                if votes[c][pic] > best_n:
                    best_n = votes[c][pic]
                    best = pic
            result[self.trainer_types[c]] = best
        return result

    # ---- export ----

    # ---------------- machines, tutors, egg moves, habitats, berries, item icons ----------------

    def pointer_targets(self):
        """sorted distinct targets of all ROM pointers"""
        return _cached(self.rom, 'pointer_targets', lambda: sorted(set(t for _, t in self.rom.pointer_list())))

    def tm_item_count(self):
        return sum(1 for name in self.items if re.match(r'^(TM|HM)\d+$', name))

    def find_tm_moves(self):
        """the TM/HM move list: u16[number of TM/HM items], all valid and distinct moves.
        The decomps contain copies of it (sTMHMMoves_Duplicate): the last of the largest group of similar lists."""
        return _cached(self.rom, 'tm_moves', self._find_tm_moves)

    def _find_tm_moves(self):
        rom = self.rom
        n = self.tm_item_count()
        mc = self.move_count
        if n < 2:
            return []
        words = array('H')
        words.frombytes(rom.d[:rom.n & ~1])
        if sys.byteorder != 'little':
            words.byteswap()
        valid = bytes(1 if 0 < v < mc else 0 for v in words)
        candidates = []
        for m in re.finditer(b'\x01{%d,}' % n, valid):
            s = m.start()
            if m.end() - s == n and len(set(words[s:s + n])) == n:
                candidates.append(s)
        best = []
        for c in candidates:
            group = [d for d in candidates if 5 * sum(1 for k in range(n) if words[c + k] == words[d + k]) >= 4 * n]
            if len(group) > len(best):
                best = group
        if not best:
            return []
        return list(words[best[-1]:best[-1] + n])

    def find_tm_learnsets(self):
        """u32[species][2] bit arrays: entry 0 empty, no bits above the TM count, every TM learnable by someone.
        The table with the most different learnsets."""
        return _cached(self.rom, 'tm_learnsets', self._find_tm_learnsets)

    def _find_tm_learnsets(self):
        rom = self.rom
        n = len(self.find_tm_moves())
        count = self.analysis.species_count
        if n < 2 or n > 64 or count < 2:
            return -1
        full = (1 << n) - 1
        best, best_score = -1, 0
        for t in self.pointer_targets():
            if t % 4 or t + 8 * count > rom.n or rom.read32(t) != 0 or rom.read32(t + 4) != 0:
                continue
            all_bits = 0
            values = set()
            ok = True
            for sp in range(1, count):
                v = (rom.read32(t + 8 * sp) & 0xFFFFFFFF) | ((rom.read32(t + 8 * sp + 4) & 0xFFFFFFFF) << 32)
                if v & ~full:
                    ok = False
                    break
                all_bits |= v
                values.add(v)
            if ok and all_bits == full and len(values) > best_score:
                best, best_score = t, len(values)
        return best

    def tm_learnset(self, table, sp):
        rom = self.rom
        return (rom.read32(table + 8 * sp) & 0xFFFFFFFF) | ((rom.read32(table + 8 * sp + 4) & 0xFFFFFFFF) << 32)

    def find_tutors(self):
        """(moves, learnset table, entry size): a u32 (RSE) or u16 (FRLG) bit array per species, directly
        behind the tutor move list u16[number of bits]. The table that agrees best with the TM learnsets
        (species without TM moves don't learn tutor moves either)."""
        return _cached(self.rom, 'tutors', self._find_tutors)

    def _find_tutors(self):
        rom = self.rom
        count = self.analysis.species_count
        tm = self.find_tm_learnsets()
        mc = self.move_count
        if tm < 0:
            return [], -1, 0
        targets = self.pointer_targets()
        target_set = set(targets)
        has_tm = [self.tm_learnset(tm, sp) != 0 for sp in range(count)]
        best, best_score = ([], -1, 0), 0
        for t in targets:
            for size in (4, 2):
                if t % size or t + size * count > rom.n:
                    continue
                rd = rom.read32 if size == 4 else rom.read16
                if rd(t) != 0:
                    continue
                bits = 0
                agree = 0
                for sp in range(1, count):
                    v = rd(t + size * sp) & 0xFFFFFFFF
                    bits |= v
                    if (v != 0) == has_tm[sp]:
                        agree += 1
                k = bits.bit_length()
                if k < 4 or bits != (1 << k) - 1 or agree <= best_score:
                    continue
                for pad in (0, 2):
                    start = t - pad - 2 * k
                    if start not in target_set or (pad and rom.read16(t - 2) != 0):
                        continue
                    moves = [rom.read16(start + 2 * i) for i in range(k)]
                    if all(0 < m < mc for m in moves) and len(set(moves)) == k:
                        best, best_score = (moves, t, size), agree
                        break
        return best

    def find_egg_moves(self):
        """{species: [moves]} from the list of 20000 + species markers followed by moves, ended by 0xFFFF"""
        return _cached(self.rom, 'egg_moves', self._find_egg_moves)

    def _find_egg_moves(self):
        rom = self.rom
        count = self.analysis.species_count
        mc = self.move_count
        best = {}
        for t in self.pointer_targets():
            if t % 2 or not (20000 < rom.read16(t) < 20000 + count):
                continue
            result = {}
            p = t
            current = None
            ok = True
            while p + 2 <= rom.n:
                v = rom.read16(p)
                p += 2
                if v == 0xFFFF:
                    break
                if 20000 < v < 20000 + count:
                    current = result.setdefault(v - 20000, [])
                elif 0 < v < mc:
                    current.append(v)
                else:
                    ok = False
                    break
            if ok and len(result) >= 20 and len(result) > len(best):
                best = result
        return best

    def find_habitats(self):
        """{species: habitat} from the FRLG Pokédex categories: 9 x {pages, u8 count}, page = {u16 *species, u8 count <= 4}"""
        return _cached(self.rom, 'habitats', self._find_habitats)

    def _find_habitats(self):
        rom = self.rom
        count = self.analysis.species_count

        def page_species(p):
            sp_list = rom.read_offset(p)
            n = rom.read8(p + 4)
            if sp_list < 0 or not 1 <= n <= 4 or rom.read8(p + 5) or rom.read16(p + 6):
                return None
            species = [rom.read16(sp_list + 2 * i) for i in range(n)]
            return species if all(0 < s < count for s in species) else None

        def category(e):
            pages = rom.read_offset(e)
            n = rom.read8(e + 4)
            if pages < 0 or n == 0 or rom.read8(e + 5) or rom.read16(e + 6):
                return None
            species = []
            for i in range(n):
                s = page_species(pages + 8 * i)
                if s is None:
                    return None
                species += s
            return species

        for t in self.pointer_targets():
            if t % 4 or t + 8 * len(HABITATS) > rom.n:
                continue
            result = {}
            for i, habitat in enumerate(HABITATS):
                species = category(t + 8 * i)
                if species is None:
                    break
                for s in species:
                    result.setdefault(s, habitat)
            else:
                if len(result) >= 100:
                    return result
        return {}

    def find_berries(self):
        """gBerries: {name[7], firmness, u16 size, maxYield, minYield, *desc1, *desc2, stageDuration, 6 flavors}"""
        return _cached(self.rom, 'berries', self._find_berries)

    def valid_berry(self, e):
        rom = self.rom
        name = rom.read_bytes(e, 7)
        end = name.find(b'\xff')
        if end < 1 or any(c == 0 for c in name[:end]):
            return False
        return (1 <= rom.read8(e + 7) <= 5 and 0 < rom.read8(e + 0xB) <= rom.read8(e + 0xA)
                and rom.read_offset(e + 0xC) >= 0 and rom.read_offset(e + 0x10) >= 0 and rom.read8(e + 0x14) > 0)

    def _find_berries(self):
        rom = self.rom
        best, best_n = -1, 0
        for t in self.pointer_targets():
            if t % 4:
                continue
            n = 0
            while t + 0x1C * (n + 1) <= rom.n and self.valid_berry(t + 0x1C * n):
                n += 1
            if n > best_n:
                best, best_n = t, n
        if best_n < 10:
            return []
        return [(qt_trimmed(rom.read_fixed_text(best + 0x1C * i, 7)), rom.read8(best + 0x1C * i + 0x14),
                 rom.read8(best + 0x1C * i + 0xB), rom.read8(best + 0x1C * i + 0xA)) for i in range(best_n)]

    def find_item_icons(self):
        """{icon, palette} pairs, both LZ77 (24x24 4bpp = 0x120 bytes, 16 colors = 0x20 bytes)"""
        rom = self.rom

        def lz_size(p):
            return rom.read24(p + 1) if p >= 0 and rom.read8(p) == 0x10 else -1

        def count(p):
            n = 0
            while n < 4096 and lz_size(rom.read_offset(p + 8 * n)) == 0x120 and lz_size(rom.read_offset(p + 8 * n + 4)) == 0x20:
                n += 1
            return n

        tables = OffsetFinder().find_longest_tables(rom, count, 20, 1)
        if not tables:
            return -1, 0
        return tables[0], count(tables[0])

    def export_item_icons(self, folder, scale):
        """Graphics/Items/<ITEM>.png, 000.png (no item) and back.png (the entry after the last item)"""
        rom = self.rom
        table, n = self.find_item_icons()
        if table < 0:
            return 0
        mkpath(folder)
        written = 0
        for i in range(n):
            if i == 0:
                name = "000"
            elif i < len(self.items):
                name = self.items[i]
            elif i == len(self.items):
                name = "back"
            else:
                break
            if not name:
                continue
            img = gba_image(rom, gba_palette(rom, rom.read_offset(table + 8 * i + 4), True),
                            rom.read_offset(table + 8 * i), 24, 24)
            (img.scaled2() if scale else img).save(folder + name + ".png")
            written += 1
        return written

    def export_pbs(self, pbs_dir, essentials_pbs, pokemon, trainers, merge=False, progress=None, lose_texts=None):
        rom = self.rom
        a = self.analysis
        res = {"species": 0, "trainers": 0, "trainer_types": 0, "berries": 0, "missing": []}
        out = pbs_dir if pbs_dir.endswith('/') else pbs_dir + '/'
        mkpath(out)
        ess = essentials_pbs
        if ess and not ess.endswith('/'):
            ess += '/'

        known_moves = known_items = known_abilities = known_types = set()
        if ess:
            known_moves = pbs_ids(ess + "moves.txt")
            known_items = pbs_ids(ess + "items.txt")
            known_abilities = pbs_ids(ess + "abilities.txt")
            pbs_ids(ess + "pokemon.txt")
            known_types = pbs_ids(ess + "types.txt")
        missing = set()

        def check(known, kind, i):
            if known and i and i not in known:
                missing.add(kind + " " + i)
            return i

        def item(i):
            return check(known_items, "item", self.items[i]) if 0 < i < len(self.items) else ""

        def move(i):
            return check(known_moves, "move", self.moves[i]) if 0 < i < len(self.moves) else ""

        def ability(i):
            return check(known_abilities, "ability", self.abilities[i]) if 0 < i < len(self.abilities) else ""

        def mon(i):
            return self.species[i] if 0 < i < len(self.species) else ""

        # ---------------- pokemon.txt ----------------
        if pokemon:
            if progress:
                progress("Reading species data", 0, 2)
            info = self.find_species_info()
            learnsets = self.find_learnsets()
            evolutions, evo_stride = self.find_evolutions()
            natdex = self.find_national_dex_table()
            dex, dex_stride = self.find_dex_entries()
            dex_count = self.count_dex_entries(dex, dex_stride)
            tm_moves = self.find_tm_moves()
            tm_learnsets = self.find_tm_learnsets()
            tutor_moves, tutor_learnsets, tutor_size = self.find_tutors()
            egg_moves = self.find_egg_moves()
            habitats = self.find_habitats()

            if info >= 0:
                s = [PBS_HEADER + "\n"]
                genders = ["AlwaysMale", "FemaleOneEighth", "Female25Percent", "Female50Percent", "Female75Percent",
                           "AlwaysFemale", "Genderless"]
                growth = ["Medium", "Erratic", "Fluctuating", "Parabolic", "Fast", "Slow"]
                eggs = ["Undiscovered", "Monster", "Water1", "Bug", "Flying", "Field", "Fairy", "Grass", "Humanlike",
                        "Water3", "Mineral", "Amorphous", "Water2", "Ditto", "Dragon", "Undiscovered"]
                colors = ["Red", "Blue", "Yellow", "Green", "Black", "Brown", "Purple", "Gray", "White", "Pink"]
                stats = ["HP", "ATTACK", "DEFENSE", "SPEED", "SPECIAL_ATTACK", "SPECIAL_DEFENSE"]
                evo_methods = [("", 0), ("Happiness", 0), ("HappinessDay", 0), ("HappinessNight", 0), ("Level", 1),
                               ("Trade", 0), ("TradeItem", 2), ("Item", 2), ("AttackGreater", 1), ("AtkDefEqual", 1),
                               ("DefenseGreater", 1), ("Silcoon", 1), ("Cascoon", 1), ("Ninjask", 1), ("Shedinja", 1),
                               ("Beauty", 1)]
                r8, r16 = rom.read8, rom.read16
                for sp in range(1, len(self.species)):
                    if self.species[sp] == '':
                        continue
                    e = info + 0x1C * sp
                    if r8(e) == 0:
                        continue
                    name = proper_case(qt_trimmed(rom.read_fixed_text(a.species_names + 11 * sp, 11)))
                    s.append("#-------------------------------\n")
                    s.append("[" + self.species[sp] + "]\n")
                    s.append("Name = " + name + "\n")
                    t1, t2 = r8(e + 6), r8(e + 7)
                    type1 = check(known_types, "type", self.type_id_rom(t1))
                    type2 = check(known_types, "type", self.type_id_rom(t2))
                    s.append("Types = " + type1 + ("," + type2 if t2 != t1 else "") + "\n")
                    s.append("BaseStats = %d,%d,%d,%d,%d,%d\n" % (r8(e), r8(e + 1), r8(e + 2), r8(e + 3), r8(e + 4), r8(e + 5)))
                    g = r8(e + 0x10)
                    gi = 0 if g == 0 else 5 if g == 254 else 6 if g == 255 else 1 if g < 47 else 2 if g < 95 else 3 if g < 159 else 4
                    s.append("GenderRatio = " + genders[gi] + "\n")
                    s.append("GrowthRate = " + growth[min(5, r8(e + 0x13))] + "\n")
                    s.append("BaseExp = %d\n" % r8(e + 9))
                    ev = r16(e + 0x0A)
                    evs = []
                    for i in range(6):
                        if (ev >> (2 * i)) & 3:
                            evs += [stats[i], str((ev >> (2 * i)) & 3)]
                    if evs:
                        s.append("EVs = " + ",".join(evs) + "\n")
                    s.append("CatchRate = %d\n" % r8(e + 8))
                    s.append("Happiness = %d\n" % r8(e + 0x12))
                    abil = []
                    for i in range(2):
                        ab = ability(r8(e + 0x16 + i))
                        if ab and ab not in abil:
                            abil.append(ab)
                    if abil:
                        s.append("Abilities = " + ",".join(abil) + "\n")
                    if learnsets >= 0:
                        lst = []
                        for level, mv in self.learnset(rom.read_offset(learnsets + 4 * sp)):
                            mname = move(mv)
                            if mname:
                                lst += [str(level), mname]
                        if lst:
                            s.append("Moves = " + ",".join(lst) + "\n")
                    tutor = set()
                    if tm_learnsets >= 0:
                        bits = self.tm_learnset(tm_learnsets, sp)
                        tutor.update(move(tm_moves[i]) for i in range(len(tm_moves)) if (bits >> i) & 1)
                    if tutor_learnsets >= 0:
                        bits = (rom.read32(tutor_learnsets + 4 * sp) & 0xFFFFFFFF if tutor_size == 4
                                else rom.read16(tutor_learnsets + 2 * sp))
                        tutor.update(move(tutor_moves[i]) for i in range(len(tutor_moves)) if (bits >> i) & 1)
                    tutor.discard("")
                    if tutor:
                        s.append("TutorMoves = " + ",".join(sorted(tutor)) + "\n")
                    egg = set(move(m) for m in egg_moves.get(sp, ()))
                    egg.discard("")
                    if egg:
                        s.append("EggMoves = " + ",".join(sorted(egg)) + "\n")
                    egg_groups = []
                    for i in range(2):
                        eg = eggs[min(15, r8(e + 0x14 + i))]
                        if eg not in egg_groups:
                            egg_groups.append(eg)
                    s.append("EggGroups = " + ",".join(egg_groups) + "\n")
                    s.append("HatchSteps = %d\n" % (r8(e + 0x11) * 256))
                    dexnum = r16(natdex + 2 * (sp - 1)) if natdex >= 0 else -1
                    if dex >= 0 and 0 < dexnum < dex_count:
                        dd = dex + dex_stride * dexnum
                        s.append("Height = %.1f\n" % (r16(dd + 0x0C) / 10.0))
                        s.append("Weight = %.1f\n" % (r16(dd + 0x0E) / 10.0))
                        s.append("Color = " + colors[min(9, r8(e + 0x19) & 0x7F)] + "\n")
                        if sp in habitats:
                            s.append("Habitat = " + habitats[sp] + "\n")
                        s.append("Category = " + proper_case(qt_trimmed(rom.read_fixed_text(dd, 12))) + "\n")
                        text = [" ".join(para) for para in rom.read_message(rom.read_offset(dd + 0x10))]
                        s.append("Pokedex = " + qt_simplified(" ".join(text)) + "\n")
                    else:
                        s.append("Height = 1.0\nWeight = 10.0\n")
                        s.append("Color = " + colors[min(9, r8(e + 0x19) & 0x7F)] + "\n")
                        if sp in habitats:
                            s.append("Habitat = " + habitats[sp] + "\n")
                    if dexnum > 0:
                        gen = next((g + 1 for g, last in enumerate(GENERATION_ENDS) if dexnum <= last), 0)
                        if gen:
                            s.append("Generation = %d\n" % gen)
                    common, rare = item(r16(e + 0x0C)), item(r16(e + 0x0E))
                    if common and common == rare:
                        s.append("WildItemUncommon = " + common + "\n")
                    else:
                        if common:
                            s.append("WildItemCommon = " + common + "\n")
                        if rare:
                            s.append("WildItemRare = " + rare + "\n")
                    if evolutions >= 0:
                        evos = []
                        for i in range(5):
                            ev_e = evolutions + evo_stride * (5 * sp + i)
                            method, param, target = r16(ev_e), r16(ev_e + 2), r16(ev_e + 4)
                            if method == 0 or mon(target) == '':
                                continue
                            part = mon(target) + ","
                            if method >= len(evo_methods):
                                part += "Method%d,%d" % (method, param)
                            else:
                                part += evo_methods[method][0]
                                if evo_methods[method][1] == 1:
                                    part += "," + str(param)
                                elif evo_methods[method][1] == 2:
                                    part += "," + item(param)
                            evos.append(part)
                        if evos:
                            s.append("Evolutions = " + ",".join(evos) + "\n")
                    res["species"] += 1
                write_pbs(out + "pokemon.txt", ''.join(s), merge)

            # berry_plants.txt: growth time and yield of the berries that are items
            s = [PBS_HEADER + "\n"]
            written = set()
            for name, hours, low, high in self.find_berries():
                bid = essentials_internal_names([name + "BERRY"])[0]
                if not bid or bid not in self.items or bid in written:
                    continue
                check(known_items, "item", bid)
                written.add(bid)
                s.append("#-------------------------------\n")
                s.append("[" + bid + "]\n")
                s.append("HoursPerStage = %d\n" % hours)
                s.append("DryingPerHour = 15\n")
                s.append("Yield = %d,%d\n" % (low, high))
                res["berries"] += 1
            if written:
                write_pbs(out + "berry_plants.txt", ''.join(s), merge)

        # ---------------- trainer_types.txt / trainers.txt ----------------
        if trainers:
            if progress:
                progress("Reading trainers", 1, 2)
            table = self.find_trainers()
            count, _ = self.count_trainers(table)
            money = self.find_trainer_money()
            base_money = {}
            money_entries = 0
            while money >= 0 and money_entries < 256 and rom.read8(money + 4 * money_entries) != 0xFF:
                base_money[rom.read8(money + 4 * money_entries)] = rom.read8(money + 4 * money_entries + 1)
                money_entries += 1
            default_money = rom.read8(money + 4 * money_entries + 1) if money >= 0 else 30

            genders = {}
            for i in range(1, count):
                e = table + 0x28 * i
                if rom.read8(e + 0x20) == 0:
                    continue
                c = rom.read8(e + 1)
                g = genders.setdefault(c, [0, 0])
                if rom.read8(e + 2) & 0x80:
                    g[1] += 1
                else:
                    g[0] += 1

            s = [PBS_HEADER + "\n"]
            for c in range(len(self.trainer_types)):
                if self.trainer_types[c] == '':
                    continue
                g = genders.get(c, [0, 0])
                gender = "Mixed" if g[0] > 0 and g[1] > 0 else ("Female" if g[1] > 0 else "Male")
                s.append("#-------------------------------\n")
                s.append("[" + self.trainer_types[c] + "]\n")
                s.append("Name = " + proper_case(self.trainer_type_names[c]) + "\n")
                s.append("Gender = " + gender + "\n")
                s.append("BaseMoney = %d\n" % base_money.get(c, default_money))
                res["trainer_types"] += 1
            write_pbs(out + "trainer_types.txt", ''.join(s), merge)

            if table >= 0:
                s = [PBS_HEADER + "\n"]
                versions = {}
                for i in range(1, count):
                    e = table + 0x28 * i
                    size = rom.read8(e + 0x20)
                    party = rom.read_offset(e + 0x24)
                    c = rom.read8(e + 1)
                    if size == 0 or party < 0 or c >= len(self.trainer_types) or self.trainer_types[c] == '':
                        continue
                    name = proper_case(qt_trimmed(rom.read_fixed_text(e + 4, 12)))
                    if not name:
                        name = "Trainer"
                    name = name.replace(",", " ")
                    key = self.trainer_types[c] + "," + name
                    version = versions.get(key, 0)
                    versions[key] = version + 1
                    s.append("#-------------------------------\n")
                    s.append("# gTrainers[%d]%s\n" % (i, " (double battle)" if rom.read8(e + 0x18) else ""))
                    s.append("[" + key + ("," + str(version) if version > 0 else "") + "]\n")
                    bag = []
                    for k in range(4):
                        it = item(rom.read16(e + 0x10 + 2 * k))
                        if it:
                            bag.append(it)
                    if bag:
                        s.append("Items = " + ",".join(bag) + "\n")
                    if lose_texts and i in lose_texts:
                        s.append("LoseText = " + pbs_text(lose_texts[i]) + "\n")
                    flags = rom.read8(e)
                    mon_size = 16 if (flags & 1) else 8
                    for mm in range(size):
                        pm = party + mon_size * mm
                        iv, level, sp = rom.read16(pm), rom.read8(pm + 2), rom.read16(pm + 4)
                        if mon(sp) == '':
                            continue
                        if level > 100:
                            s.append("    # level %d in the ROM, Essentials allows max. 100\n" % level)
                        s.append("Pokemon = %s,%d\n" % (mon(sp), min(level, 100)))
                        moves_at = -1
                        if flags & 2:
                            held = item(rom.read16(pm + 6))
                            if held:
                                s.append("    Item = " + held + "\n")
                            moves_at = pm + 8 if (flags & 1) else -1
                        elif flags & 1:
                            moves_at = pm + 6
                        if moves_at >= 0:
                            ms = []
                            for k in range(4):
                                mv = move(rom.read16(moves_at + 2 * k))
                                if mv:
                                    ms.append(mv)
                            if ms:
                                s.append("    Moves = " + ",".join(ms) + "\n")
                        if iv > 0:
                            s.append("    IV = %d\n" % min(31, iv * 31 // 255))
                    res["trainers"] += 1
                write_pbs(out + "trainers.txt", ''.join(s), merge)

        # definitions of the missing moves / abilities / items / types
        move_data = self.find_move_data()
        move_descriptions = self.find_move_descriptions()
        moves_txt, abilities_txt, items_txt, types_txt = [], [], [], []
        type_chart = -1
        for m in sorted(missing):
            kind, mid = m.split(' ', 1)
            if kind == "move":
                moves_txt.append(self.move_section(self.moves.index(mid) if mid in self.moves else -1, move_data, move_descriptions))
            elif kind == "ability":
                abilities_txt.append(self.ability_section(self.abilities.index(mid) if mid in self.abilities else -1))
            elif kind == "item":
                items_txt.append(self.item_section(self.items.index(mid) if mid in self.items else -1))
            elif kind == "type":
                if type_chart < 0:
                    type_chart = self.find_type_chart()
                for t in range(64):
                    if self.type_id_rom(t) == mid:
                        types_txt.append(self.type_section(t, type_chart))
                        break
        target = out  # the definitions are written next to the exported files (merged into existing ones)
        if target:
            for fname, parts in (("moves.txt", moves_txt), ("abilities.txt", abilities_txt),
                                 ("items.txt", items_txt), ("types.txt", types_txt)):
                text = ''.join(parts)
                if text:
                    write_pbs(target + fname, text, merge)

        res["missing"] = sorted(missing)
        if res["missing"]:
            lines = ["# IDs used by the exported PBS files that are not defined in " + ess + "\n",
                     "# They were added to moves.txt / abilities.txt / items.txt (data from the ROM, FunctionCode = None).\n"
                     if merge else
                     "# Definitions (data from the ROM) are in moves.txt / abilities.txt / items.txt of this folder.\n"]
            lines += [m + "\n" for m in res["missing"]]
            write_text(out + "missing_ids.txt", ''.join(lines))
        if progress:
            progress("Data done", 2, 2)
        return res

    def find_move_data(self):
        rom = self.rom
        move_count = self.move_count

        def valid(e):
            return (rom.read8(e + 2) < 32 and rom.read8(e + 3) <= 100 and rom.read8(e + 4) <= 64
                    and rom.read8(e + 5) <= 100 and rom.read8(e + 6) <= 0x7F)

        def count(offset):
            n = 1
            while n < move_count and valid(offset + 12 * n) and rom.read8(offset + 12 * n + 4) > 0:
                n += 1
            return n
        offset = rom.read_offset(0x1CC)
        if offset >= 0 and count(offset) >= move_count * 9 // 10:
            return offset
        p = 0
        while p + 12 * move_count < rom.n:
            if rom.read32(p) == 0 and rom.read8(p + 12 + 4) != 0 and count(p) >= move_count * 9 // 10:
                return p
            p += 4
        return -1

    def find_move_descriptions(self):
        rom = self.rom
        wanted = self.move_count - 1
        best = -1
        best_diff = 1 << 30
        min_pos = 0
        for p, t in rom.pointer_list():
            if p < min_pos:
                continue
            if not (p + 4 * wanted < rom.n):
                break
            if not rom.is_text(t, 5, 200, True):
                continue
            if p >= 4 and rom.read_offset(p - 4) >= 0 and rom.is_text(rom.read_offset(p - 4), 5, 200, True):
                continue
            n = 0
            while n < 4096 and rom.read_offset(p + 4 * n) >= 0 and rom.is_text(rom.read_offset(p + 4 * n), 5, 200, True):
                n += 1
            diff = abs(n - wanted)
            if diff < best_diff and diff <= 5:
                best_diff = diff
                best = p
            min_pos = p + 4 * max(0, n - 1) + 4
        return best

    def move_section(self, mv, move_data, descriptions):
        rom = self.rom
        if mv <= 0 or mv >= len(self.moves):
            return ""
        name = proper_case(qt_trimmed(rom.read_fixed_text(OffsetFinder().find_move_name_offset(rom) + 13 * mv, 13)))
        l = ["#-------------------------------", "[" + self.moves[mv] + "]", "Name = " + name]
        e = move_data + 12 * mv if move_data >= 0 else -1
        t = rom.read8(e + 2) if e >= 0 else 0
        power = rom.read8(e + 1) if e >= 0 else 0
        l.append("Type = " + self.type_id_rom(t))
        l.append("Category = " + ("Status" if power == 0 else ("Physical" if t < 9 else "Special")))
        if power > 0:
            l.append("Power = %d" % power)
        l.append("Accuracy = %d" % (rom.read8(e + 3) if e >= 0 else 100))
        l.append("TotalPP = %d" % (max(1, rom.read8(e + 4)) if e >= 0 else 10))
        target = rom.read8(e + 6) if e >= 0 else 0
        tt = "NearOther"
        for bit, nm in ((0x40, "FoeSide"), (0x20, "AllNearOthers"), (0x10, "User"), (0x08, "AllNearFoes"),
                        (0x04, "RandomNearFoe"), (0x02, "UserOrNearAlly"), (0x01, "None")):
            if target & bit:
                tt = nm
                break
        l.append("Target = " + tt)
        priority = to_int8(rom.read8(e + 7)) if e >= 0 else 0
        if priority != 0:
            l.append("Priority = %d" % priority)
        l.append("FunctionCode = None")
        flags = []
        f = rom.read8(e + 8) if e >= 0 else 0
        if f & 0x01:
            flags.append("Contact")
        if f & 0x02:
            flags.append("CanProtect")
        if f & 0x10:
            flags.append("CanMirrorMove")
        if flags:
            l.append("Flags = " + ",".join(flags))
        description = ""
        if descriptions >= 0:
            for p in rom.read_message(rom.read_offset(descriptions + 4 * (mv - 1))):
                description += " ".join(p) + " "
        description = qt_simplified(description)
        l.append("Description = " + (description if description else name))
        return "\n".join(l) + "\n"

    def ability_section(self, ab):
        rom = self.rom
        if ab <= 0 or ab >= len(self.abilities):
            return ""
        name = proper_case(qt_trimmed(rom.read_fixed_text(rom.read_offset(0x1C0) + 13 * ab, 13)))
        description = ""
        table = rom.read_offset(0x1C4)
        if table >= 0:
            for p in rom.read_message(rom.read_offset(table + 4 * ab)):
                description += " ".join(p) + " "
        description = qt_simplified(description)
        l = ["#-------------------------------", "[" + self.abilities[ab] + "]", "Name = " + name,
             "Description = " + (description if description else name)]
        return "\n".join(l) + "\n"

    def item_section(self, it):
        rom = self.rom
        if it <= 0 or it >= len(self.items) or self.analysis.items < 0:
            return ""
        e = self.analysis.items + 0x2C * it
        name = qt_trimmed(rom.read_fixed_text(e, 14))
        if not re.match(r'^(TM|HM)\d+$', name):
            name = proper_case(name)
        # POCKET_* -> Essentials pockets (RSE: items, balls, TMs/HMs, berries, key items;
        # FRLG: items, key items, balls, TM case, berry pouch)
        pockets = [1, 1, 3, 4, 5, 8] if self.analysis.engine.engine == ENGINE_RSE else [1, 1, 8, 3, 4, 5]
        pocket = rom.read8(e + 0x1A)
        description = ""
        for p in rom.read_message(rom.read_offset(e + 0x14)):
            description += " ".join(p) + " "
        description = qt_simplified(description)
        l = ["#-------------------------------", "[" + self.items[it] + "]", "Name = " + name,
             "NamePlural = " + name + "s", "Pocket = %d" % (pockets[pocket] if pocket < 6 else 1),
             "Price = %d" % rom.read16(e + 0x10)]
        machine = re.match(r'^(TM|HM)\d+$', self.items[it])
        tm_moves = self.find_tm_moves() if machine else []
        index = sum(1 for i in range(1, it) if re.match(r'^(TM|HM)\d+$', self.items[i]))
        if index < len(tm_moves) and 0 < tm_moves[index] < len(self.moves):
            l += ["FieldUse = " + machine.group(1), "Move = " + self.moves[tm_moves[index]]]
        l.append("Description = " + (description if description else name))
        return "\n".join(l) + "\n"


# =====================================================================
# ProjectExporter
# =====================================================================

class Options:
    def __init__(self):
        self.layered_tilesets = True
        self.person_sprites = True
        self.pbs_files = True
        self.essentials_names = True
        self.scale_sprites = True
        self.icons = True
        self.songs = True
        self.cries = True
        self.pbs_pokemon = True
        self.pbs_trainers = True
        self.trainer_type_graphics = True
        self.map_previews = False  # map_preview/MapXXX_NAME.png (every map rendered)


def map_preview_name(map_id, map_name):
    """file name of a map preview: Map001_PALLET_TOWN.png"""
    safe = ""
    for c in map_name:
        if ('0' <= c <= '9') or ('A' <= c <= 'Z') or ('a' <= c <= 'z'):
            safe += c
        elif safe and not safe.endswith('_'):
            safe += '_'
    safe = safe.rstrip('_')
    name = "Map%03d" % map_id
    if safe:
        name += "_" + safe
    return name + ".png"


class ProjectExporter:
    def __init__(self, rom, analysis, output_dir):
        self.rom = rom
        self.analysis = analysis
        if not output_dir.endswith(os.sep) and not output_dir.endswith('/'):
            output_dir += os.sep
        self.output_dir = output_dir
        self.lose_texts = {}  # trainer id -> lose text, collected by export_maps

    def compile_dat(self, pbs_dir, data_dir, bases):
        """compiles PBS files into Essentials .dat files, returns the messages"""
        messages = []
        for base in bases:
            r = compile_pbs_to_dat(pbs_dir, data_dir, base)
            if isinstance(r, str):
                messages.append(r)
            elif r > 0:
                messages.append("%s.dat: %d entries" % (base, r))
        return messages

    def create_project_files(self):
        out = self.output_dir
        mkpath(out + "Data")
        if not os.path.exists(out + "Game.rxproj"):
            write_file(out + "Game.rxproj", b"RPGXP 1.05")
        for name in ("Actors", "Animations", "Armors", "Classes", "CommonEvents", "Enemies", "Items", "Skills",
                     "States", "System", "Scripts", "Troops", "Weapons"):
            f = out + "Data" + os.sep + name + ".rxdata"
            if not os.path.exists(f):
                Writer([None], f)

    def export_maps(self, options, progress=None):
        rom = self.rom
        a = self.analysis
        out = self.output_dir

        def report(m, d, t):
            if progress:
                progress(m, d, t)
        mkpath(out + "Graphics/Tilesets")
        mkpath(out + "Graphics/Characters")
        mkpath(out + "Data")

        report("Reading maps", 0, 4)
        exporter = MapExporter(out + "Graphics/Tilesets")
        exporter.set_engine(a.engine)
        map_data = exporter.export_maps(rom, a.map_groups)
        map_names = (exporter.export_names_FR_LG(rom, a.map_names) if a.map_names_fr_format
                     else exporter.export_names_RU_SA_EM(rom, a.map_names))

        te = exporter.tileset_exporter
        report("Rendering %d primary and %d secondary tilesets" % (len(te.primary_tilesets), len(te.secondary_tilesets)), 1, 4)
        tileset_pos_information = te.generate_tilesets_individually(rom, options.layered_tilesets)

        report("Writing RPG Maker files", 2, 4)
        self.create_project_files()
        converter = MapToRXIO(rom, out + "Data", map_data, tileset_pos_information, map_names)
        converter.engine = a.engine
        converter.species_names = RomAnalysis.species_internal_names(rom, a.species_names, a.species_count)
        data = DataExporter(rom, a)
        converter.item_names = data.items
        converter.context.move_names = data.moves
        converter.context.trainers = data.trainer_battle_ids()
        if options.pbs_files:
            converter.encounters = exporter.export_encounters(rom, a.encounters)
        converter.pbs_path = out + "PBS" + os.sep
        if options.songs and a.song_table >= 0:
            converter.bgm_names = SoundExporter(rom).bgm_names(a.song_table)
            converter.context.audio = SoundExporter(rom).song_files(a.song_table)
        if options.pbs_files:
            sections = [m.get("name_index", 0) for group in map_data for m in group]
            converter.town_map = TownMap(rom, a, map_data, map_names, min(sections) if sections else 0, a.engine)
        converter.progress = lambda done, total: report("Writing map %d / %d" % (done, total), done, total)
        converter.write_data_to_rxio_files()
        self.lose_texts = converter.context.lose_texts
        if options.pbs_files:
            if converter.town_map.regions:
                report("Rendering the town map", 3, 4)
                mkpath(out + "Graphics/UI/Town Map")
                converter.town_map.render(te, out + "Graphics/UI/Town Map/")
            for m in self.compile_dat(out + "PBS", out + "Data", ("encounters", "map_metadata", "town_map")):
                if "not written" in m:
                    qdebug(m)

        if options.map_previews:
            # every map as one image (same map ids as Data/MapXXX.rxdata)
            dir_preview = out + "map_preview" + os.sep
            mkpath(dir_preview)
            total = sum(len(group) for group in map_data)
            map_id = 1
            for group in map_data:
                for m in group:
                    if map_id % 50 == 0:
                        report("Rendering map preview %d / %d" % (map_id, total), map_id, total)
                    w, h = m.get("width", 0), m.get("height", 0)
                    if w > 0 and h > 0:
                        img = te.render_map(rom, m.get("tileset1_offset", 0), m.get("tileset2_offset", 0), w, h,
                                            m.get("map_data", []))
                        img.save(dir_preview + map_preview_name(map_id, converter.map_name(m)))
                    map_id += 1

        if options.person_sprites:
            report("Exporting overworld sprites", 3, 4)
            sprite_exporter = MapExporter(out + "Graphics/Characters")
            sprite_exporter.set_engine(a.engine)
            sprite_exporter.export_map_person_sprites(rom, a.event_pics, a.event_palettes)
        report("Maps done", 4, 4)

    def export_pokemon(self, options, progress=None):
        a = self.analysis
        base = self.output_dir + "Graphics" + os.sep + "Pokemon" + os.sep
        for sub in ("Back", "Back shiny", "Front", "Front shiny", "Icons"):
            mkpath(base + sub)
        exporter = PokemonExporter(self.rom, self.output_dir)
        exporter.essentials_names_enabled = options.essentials_names
        exporter.scale_sprites = options.scale_sprites
        if progress:
            progress("Reading species names", 0, 3)
        exporter.find_pokemon_names(a.species_names, a.species_count)
        if progress:
            progress("Exporting battle sprites", 1, 3)
        exporter.export_basic_pokemon_sprites(a.front_pics, a.back_pics, a.palettes, a.shiny_palettes)
        if options.icons:
            if progress:
                progress("Exporting icons", 2, 3)
            exporter.export_icons(a.icons, a.icon_palette_indices, a.icon_palettes)
        if progress:
            progress("Pokemon done", 3, 3)

    def export_data(self, options, progress=None):
        if not options.pbs_pokemon and not options.pbs_trainers:
            return ""
        out = self.output_dir
        # always the normal PBS folder, existing files are merged (same ID replaced, everything else kept)
        pbs = out + "PBS" + os.sep
        reference = out + "PBS" if os.path.exists(out + "PBS/moves.txt") else ""
        data = DataExporter(self.rom, self.analysis)
        r = data.export_pbs(pbs, reference, options.pbs_pokemon, options.pbs_trainers, True, progress,
                            self.lose_texts)
        report = "%d species, %d trainers, %d trainer types, %d berry plants written to %s" % (
            r["species"], r["trainers"], r["trainer_types"], r["berries"], pbs)
        if r["missing"]:
            report += "\n%d IDs were not defined in the Essentials project and were %s (see missing_ids.txt)" % (
                len(r["missing"]), "added to PBS/")
        if options.pbs_pokemon:
            if progress:
                progress("Exporting item icons", 0, 1)
            icons = data.export_item_icons(out + "Graphics" + os.sep + "Items" + os.sep, options.scale_sprites)
            if icons:
                report += "\n%d item icons written to Graphics%sItems" % (icons, os.sep)
        bases = (("berry_plants",) if options.pbs_pokemon else ()) + (
            ("trainer_types", "trainers") if options.pbs_trainers else ())
        if bases:
            dat = out + "Data"  # always the normal RPG Maker data folder
            messages = self.compile_dat(pbs, dat, bases)
            if messages:
                report += "\n%s%s: %s" % (dat[len(out):], os.sep, ", ".join(messages))
        return report

    def export_audio(self, options, progress=None):
        a = self.analysis
        sound = SoundExporter(self.rom)
        species = RomAnalysis.species_internal_names(self.rom, a.species_names, a.species_count)
        sound.export_audio(self.output_dir, species, options.songs, options.cries, progress, a.song_table, a.cry_table)

    def export_trainers(self, options, progress=None):
        a = self.analysis
        out = self.output_dir
        mkpath(out + "Graphics" + os.sep + "Trainers")
        exporter = TrainerExporter(self.rom, out)
        exporter.scale_sprites = options.scale_sprites
        if progress:
            progress("Exporting trainer sprites", 0, 1)
        exporter.export_trainer_front_sprites(a.trainer_pics, a.trainer_palettes)
        if options.trainer_type_graphics:
            data = DataExporter(self.rom, a)
            pics = data.trainer_type_pics()
            for name in sorted(pics):
                img = exporter.trainer_pic(a.trainer_pics, a.trainer_palettes, pics[name])
                if img is not None:
                    img.save(out + "Graphics" + os.sep + "Trainers" + os.sep + name + ".png")
        classes = exporter.find_trainer_class_names(a.trainer_class_names)
        write_text(out + "trainer_classes.txt", ''.join("%d %s\n" % (i, c) for i, c in enumerate(classes)))
        if progress:
            progress("Trainers done", 1, 1)


# =====================================================================
# command line (same options as QCommandLineParser in main.cpp)
# =====================================================================

_OPTIONS = [
    # names, value name, description
    (["h", "help"], None, "Displays help on commandline options."),
    (["help-all"], None, "Displays help, including generic Qt options."),
    (["analyze"], "rom", "Prints the found tables of <rom>."),
    (["export"], "rom", "Exports <rom> into the output folder (positional\nargument)."),
    (["i", "input"], "rom", "Input ROM file."),
    (["o", "output"], "folder", "Output folder."),
    (["maps"], None, "Export maps, tilesets and events."),
    (["pokemon"], None, "Export Pokemon graphics."),
    (["trainers"], None, "Export trainer graphics."),
    (["audio"], None, "Export songs (MIDI + SoundFont) and cries (WAV)."),
    (["data"], None, "Export the PBS data (pokemon, berry_plants, trainers,\ntrainer_types) and the item icons."),
    (["replace-pbs"], None, "Ignored (the PBS files are always merged into PBS/)."),
    (["combined-layers"], None, "Combine bottom and top tile layer (old behaviour)."),
    (["no-scale"], None, "Do not scale sprites 2x."),
    (["rom-names"], None, "Use the names from the ROM as file names instead of\nEssentials IDs."),
    (["map-preview"], None, "Also render every map into map_preview/ (PNG)."),
]


def help_text():
    lines = ["Usage: %s [options] [rom] [output]" % sys.argv[0], "YaRHT2 - GBA ROM to Pokemon Essentials", "", "Options:"]
    for names, value, desc in _OPTIONS:
        n = ", ".join(("-" if len(x) == 1 else "--") + x for x in names)
        if value:
            n += " <%s>" % value
        dl = desc.split("\n")
        lines.append("  " + n.ljust(21) + "  " + dl[0])
        for extra in dl[1:]:
            lines.append(" " * 25 + extra)
    lines += ["", "Arguments:",
              "  rom                    Input ROM file (if not given with",
              "                         -i/--export/--analyze).",
              "  output                 Output folder (if not given with -o)."]
    return "\n".join(lines) + "\n"


def parse_args(argv):
    lookup = {}
    for names, value, _ in _OPTIONS:
        for n in names:
            lookup[n] = (names[-1], value is not None)
    values = {}
    flags = set()
    positional = []

    def fail(msg):
        sys.stderr.write("YaRHT2: %s\n" % msg)
        sys.exit(1)

    i = 0
    only_positional = False
    while i < len(argv):
        arg = argv[i]
        i += 1
        if only_positional or not arg.startswith('-') or arg == '-':
            positional.append(arg)
            continue
        if arg == '--':
            only_positional = True
            continue
        if arg.startswith('--'):
            name, eq, val = arg[2:].partition('=')
            if name not in lookup or len(name) == 1:
                fail("Unknown option '%s'." % name)
            key, takes = lookup[name]
            if takes:
                if not eq:
                    if i >= len(argv):
                        fail("Missing value after '%s'." % arg)
                    val = argv[i]
                    i += 1
                values[key] = val
            else:
                if eq:
                    fail("Unexpected value after '%s'." % arg)
                flags.add(key)
        else:
            body = arg[1:]
            if body == '?':
                flags.add('help')
                continue
            # compacted short options (-io ...)
            j = 0
            while j < len(body):
                ch = body[j]
                j += 1
                if ch not in lookup or len(ch) != 1:
                    fail("Unknown option '%s'." % ch)
                key, takes = lookup[ch]
                if takes:
                    rest = body[j:]
                    if rest.startswith('='):
                        rest = rest[1:]
                    if rest:
                        values[key] = rest
                    else:
                        if i >= len(argv):
                            fail("Missing value after '-%s'." % ch)
                        values[key] = argv[i]
                        i += 1
                    break
                flags.add(key)
    return values, flags, positional


def run_cli(argv):
    values, flags, positional = parse_args(argv)
    if 'help' in flags or 'help-all' in flags:
        sys.stdout.write(help_text())
        return 0

    def is_set(name):
        return name in values or name in flags

    out = sys.stdout
    path = ""
    if is_set("analyze"):
        path = values["analyze"]
    elif is_set("export"):
        path = values["export"]
    elif is_set("input"):
        path = values["input"]
    elif positional:
        path = positional.pop(0)
    output_dir = values["output"] if is_set("output") else (positional[0] if positional else "")
    if not path:
        # (the C++ version prints "No input ROM given" without flushing it)
        sys.stdout.write(help_text())
        return 1
    rom = GBARom(path)
    if not rom.valid:
        out.write("Could not open ROM %s\n" % path)
        return 1
    analysis = RomAnalysis.analyze(rom)
    out.write(analysis.summary() + "\n")
    out.flush()
    if is_set("analyze"):
        return 0
    if not output_dir:
        out.write("No output folder given\n")
        return 1

    exporter = ProjectExporter(rom, analysis, output_dir)
    options = Options()
    options.layered_tilesets = not is_set("combined-layers")
    options.scale_sprites = not is_set("no-scale")
    options.essentials_names = not is_set("rom-names")
    options.map_previews = is_set("map-preview")
    everything = not any(is_set(x) for x in ("maps", "pokemon", "trainers", "audio", "data"))
    last = [None]

    def progress(message, done, total):
        m = message
        if m.startswith("Writing map"):
            m = "Writing maps"
        if m.startswith("Rendering map preview"):
            m = "Rendering map previews"
        if m.startswith("Converting song"):
            m = "Converting songs"
        if m.startswith("Exporting cry"):
            m = "Exporting cries"
        if m != last[0]:
            out.write(m + "\n")
            out.flush()
            last[0] = m

    if everything or is_set("maps"):
        exporter.export_maps(options, progress)
    if everything or is_set("pokemon"):
        exporter.export_pokemon(options, progress)
    if everything or is_set("trainers"):
        exporter.export_trainers(options, progress)
    if everything or is_set("audio"):
        exporter.export_audio(options, progress)
    if everything or is_set("data"):
        out.write(exporter.export_data(options, progress) + "\n")
    out.write("done\n")
    out.flush()
    return 0


def main():
    if len(sys.argv) <= 1:
        sys.stdout.write(help_text())
        return 1
    return run_cli(sys.argv[1:])


if __name__ == "__main__":
    sys.exit(main())
