"""The QL's two chips with their meaning (ql_mcp.py's tool "chips"), from QDOS's copies of their registers.

The display control register of the ZX8301 ($18063) and the ZX8302's interrupt masks ($18021) can only be written, and reading the
ZX8302's other addresses has side effects. QDOS keeps what it wrote in its system variables.
Left out: the serial speed (SV_TMODE) and the sound (SV_SOUND). sQLux does BAUD and BEEP itself, the variables stay as they are (tried 2026-12-30).
QL Technical Guide PDF p.63-64 (display), 165-166 (system variables), 178 (the ZX8302's bits)."""
MCSTA, PCINT, SCRST, TVMOD, NETNR, CAPS, ARDEL, ARFRQ = 0x34, 0x35, 0x33, 0x32, 0x37, 0x88, 0x8C, 0x8E
# offset -> (name, bytes)
VARS = {MCSTA: ("SV_MCSTA", 1), PCINT: ("SV_PCINT", 1), SCRST: ("SV_SCRST", 1), TVMOD: ("SV_TVMOD", 1), NETNR: ("SV_NETNR", 1), CAPS: ("SV_CAPS", 2),
        ARDEL: ("SV_ARDEL", 2), ARFRQ: ("SV_ARFRQ", 2)}


def chips(base, b):
    """b: the system variables from base on, 176 bytes"""
    def row(name, o, means, title):
        n = VARS[o][1]
        v = int.from_bytes(b[o:o + n], "big")
        a = base + o
        return {"name": name, "address": f"${a:06X}", **({"last": f"${a + n - 1:06X}"} if n > 1 else {}), "value": f"${v:0{2 * n}X}", "means": means,
                "title": f"{VARS[o][0]}: {title}"}
    word = lambda o: b[o] << 8 | b[o + 1]
    mc, pc = b[MCSTA], b[PCINT]
    display = ("MODE 8: 256 x 256 dots, 8 colours and flashing" if mc & 8 else "MODE 4: 512 x 256 dots, 4 colours") + \
              f"; the picture is at {'$28000' if mc & 0x80 else '$20000'}" + ("; the picture is off" if mc & 2 else "")
    masks = [t for i, t in ((5, "gap (microdrive)"), (6, "interface (keyboard, serial input)"), (7, "transmit")) if pc >> i & 1]
    ms = lambda n: f"{n} x 20 ms = {n * 20} ms"
    return [{"name": "ZX8301", "does": "the picture", "registers": [
                row("Display", MCSTA, display, "QDOS's copy of $18063, which can only be written; a program that writes there itself does not change it"),
                row("Screen", SCRST, "shown" if b[SCRST] == 0 else "frozen (Ctrl-F5)", "0 = QDOS prints"),
                row("TV", TVMOD, "monitor" if b[TVMOD] == 0 else "TV", "what was chosen after the start: F1 monitor, F2 TV")]},
            {"name": "ZX8302", "does": "interrupts, network", "registers": [
                row("Interrupts", PCINT, "allowed: " + (", ".join(masks) or "none") + "; the 50 a second always come", "QDOS's copy of the masks in $18021"),
                row("Network", NETNR, f"this QL is station {b[NETNR]}", "SuperBASIC's NET")]},
            {"name": "IPC", "does": "the 8049: the keyboard", "registers": [
                row("Caps lock", CAPS, "on" if word(CAPS) else "off", "may be changed"),
                row("Repeat after", ARDEL, ms(word(ARDEL)), "a held key starts to repeat after this time; may be changed"),
                row("Repeat every", ARFRQ, ms(word(ARFRQ)), "the time between two repeats; may be changed")]}]
