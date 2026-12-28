#!/usr/bin/env python3
"""The QL's screen text as plain text, read from a screenshot of the kit's sQLux (make shot).

    qltext.py SHOT.png ROM OUT.txt

The QL keeps no text in memory: text is pixels, in windows that can start at any pixel. So the
screenshot is searched at every position for the characters of the system ROM's font (QL Technical
Guide p.126: lowest valid character, number of characters - 1, then 9 bytes a character with the
pixels in bits 6-2; drawn in a 6x10 cell whose top row and left column are blank). The font is
found in the ROM by that format, so Minerva and Sinclair's ROMs both work.

A character is found where the cell, with its top left pixel as the PAPER, has exactly the shape
of a font character (any PAPER and INK, so also inverse text); CSIZE 0 and 1 (6 or 8 pixels wide)
and double width or height (mode 8, CSIZE 2/3, double height) are looked for. Characters on the
same pixel row make a line, in screen order; the gaps between them become spaces (the line's
character pitch, e.g. 6 or 8 pixels, a space), and each line starts with x/6 spaces. A line of
one punctuation mark alone is left out (a piece of a cursor or of graphics). Like the C64 kit's
shot.txt: plain ASCII, no spaces at the line ends. Graphics and redefined characters are left out.
"""
import struct
import sys
import zlib


def read_png(path):
    """8-bit RGB(A) PNG -> (width, height, rows of (r, g, b) bytes)."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"qltext: {path} is no PNG")
    pos, idat = 8, b""
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
            if depth != 8 or ctype not in (2, 6) or interlace:
                sys.exit(f"qltext: {path}: only 8-bit RGB/RGBA PNGs without interlacing")
        elif kind == b"IDAT":
            idat += chunk
    raw = zlib.decompress(idat)
    bpp = 3 if ctype == 2 else 4
    stride = w * bpp
    rows, prev, p = [], bytearray(stride), 0
    for _ in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            if f == 1:
                line[x] = (line[x] + a) & 255
            elif f == 2:
                line[x] = (line[x] + b) & 255
            elif f == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 255
            elif f == 4:
                c = prev[x - bpp] if x >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append([bytes(line[x:x + 3]) for x in range(0, stride, bpp)])
        prev = line
    return w, h, rows


def find_font(rom):
    """The first block in the font format that covers ' '..'~' -> (lowest character, bytes)."""
    for i in range(len(rom) - 2):
        lo, n = rom[i], rom[i + 1]
        if lo > 0x20 or lo + n < 0x7E:
            continue
        blk = rom[i + 2:i + 2 + 9 * (n + 1)]
        if len(blk) == 9 * (n + 1) and all(b & 0x83 == 0 for b in blk) and sum(map(bool, blk)) > 3 * (n + 1):
            return lo, blk
    sys.exit("qltext: no QL font found in the ROM")


def glyph_table(lo, blk, sx, sy):
    """Shape -> character for one size: 6 columns x 10 rows, each pixel sx wide and sy high;
    a shape row holds 6*sx bits, pixel x at bit x (as the screen masks below)."""
    table = {}
    for code in range(126, 31, -1):                 # lower codes win on a tie
        rows = [0] + list(blk[9 * (code - lo):9 * (code - lo) + 9])   # the blank top row
        shape = 0
        for byte in rows:
            bits = 0
            for col in range(6):                    # bit 7 - col: column 0 is always blank
                if byte >> (7 - col) & 1:
                    bits |= ((1 << sx) - 1) << (col * sx)
            for _ in range(sy):
                shape = shape << (6 * sx) | bits
        if shape:
            table[shape] = chr(code)
    return table


SIZES = [(1, 1), (2, 1), (1, 2), (2, 2)]    # pixel width and height: CSIZE 0/1, 2/3, double height


def find_chars(w, h, rows, lo, blk):
    """Every (y, x, character, width, ink pixels) where a character of the font is drawn."""
    colours = {p for row in rows for p in row}
    masks = {}                                      # colour -> per row: bit x = pixel x is not it
    for c in colours:
        ms = []
        for row in rows:
            m = 0
            for x, p in enumerate(row):
                if p != c:
                    m |= 1 << x
            ms.append(m)
        masks[c] = ms
    found, taken = [], set()
    for sx, sy in SIZES:
        table, cw, ch = glyph_table(lo, blk, sx, sy), 6 * sx, 10 * sy
        rowmask = (1 << cw) - 1
        for y in range(h - ch + 1):
            for x in range(w - cw + 1):
                if (x, y) in taken:
                    continue
                m = masks[rows[y][x]]
                shape = 0
                for r in range(y, y + ch):
                    shape = shape << cw | (m[r] >> x) & rowmask
                c = table.get(shape)
                if c:
                    found.append((y, x, c, cw, bin(shape).count("1")))
                    taken.add((x, y))
    return found


def lines_of(found):
    by_row = {}
    for y, x, c, width, ink in found:
        by_row.setdefault(y, []).append((x, c, width, ink))
    out = []
    for y in sorted(by_row):
        chars = []
        for char in sorted(by_row[y]):
            if not chars or char[0] >= chars[-1][0] + chars[-1][2]:
                chars.append(char)
            elif char[3] > chars[-1][3]:            # with CSIZE 1's wide gaps the left part of a D
                chars[-1] = char                    # is also a "[" one pixel earlier: more ink wins
        # the line's pitch: the most common distance between neighbours (6 or 8 for CSIZE 0 or 1,
        # doubled for 2/3), else the character width
        steps = [b[0] - a[0] for a, b in zip(chars, chars[1:]) if b[0] - a[0] <= 2 * a[2] + 4]
        pitch = max(sorted(set(steps)), key=steps.count) if steps else chars[0][2]
        text, last = " " * round(chars[0][0] / 6), chars[0][0]      # the indent in CSIZE 0 columns
        text += chars[0][1]
        for x, c, _, _ in chars[1:]:
            text += " " * max(0, round((x - last) / pitch) - 1) + c
            last = x
        if len(chars) == 1 and not chars[0][1].isalnum():
            continue                                # a lone mark: a piece of a cursor or graphics
        out.append(text.rstrip())
    return out


def main():
    if len(sys.argv) != 4:
        sys.exit("usage: qltext.py SHOT.png ROM OUT.txt")
    w, h, rows = read_png(sys.argv[1])
    lo, blk = find_font(open(sys.argv[2], "rb").read())
    lines = lines_of(find_chars(w, h, rows, lo, blk))
    with open(sys.argv[3], "w") as f:
        f.write("".join(l + "\n" for l in lines))


if __name__ == "__main__":
    main()
