#!/usr/bin/env python3
"""ql_mcp.py - an MCP server (stdio, Python standard library only) for the Sinclair QL in sQLux.

An AI agent (Claude Code: the kit's .mcp.json) drives the emulated QL and debugs a program in it:
screenshots, keys, the QDOS jobs, registers, memory, disassembly, breakpoints, watches, stepping,
symbols from qld's map (qcc -ms). It talks to the debugger inside sQLux (tools/qlmcp.c) through
the socket build/mcp/ql.sock: start sQLux first with make mcp [PROG=name] [MCP_HIDDEN=1].

Addresses: $28000, 0x28000, 163840, a register (a6), a symbol (_MAIN, from the program's map),
each with +/- offsets: "a6+$68", "_MAIN+4".
"""
import base64
import hashlib
import json
import os
import re
import socket
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from m68kdis import dis  # noqa: E402
import ql_chips  # noqa: E402  (what QDOS's copies of the chips' registers mean)

KIT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(KIT, "build", "mcp")
SOCK = os.path.join(DIR, "ql.sock")
PROTO = "2025-06-18"
FLAGS = {"C": 0, "V": 1, "Z": 2, "N": 3, "X": 4}
REGS = [f"d{i}" for i in range(8)] + [f"a{i}" for i in range(8)] + ["usp", "ssp", "sr", "pc"]
# QDOS system variables (offsets from SV_BASE, $28000 on a QL; MT.INF gives it)
SV_JBBAS, SV_JBTOP = 0x68, 0x6C
JOB_HEADER = 0x68           # the job's code starts after its header


class Error(Exception):
    pass


class Session:
    def __init__(self):
        self.sock = None
        self.f = None
        self.syms = {}          # NAME -> address
        self.names = {}         # address -> name
        self.symnote = None

    # ---- the socket
    def q(self, line, timeout=10):
        for attempt in (0, 1):
            try:
                if not self.f:
                    self.sock = socket.socket(socket.AF_UNIX)
                    self.sock.connect(SOCK)
                    self.f = self.sock.makefile("rw")
                self.sock.settimeout(timeout)
                self.f.write(line + "\n")
                self.f.flush()
                out = []
                while True:
                    ln = self.f.readline()
                    if not ln:
                        raise OSError("closed")
                    ln = ln.rstrip("\n")
                    if ln == ".":
                        break
                    out.append(ln)
                break
            except OSError as e:
                self.f = None
                if attempt or line == "quit":
                    if line == "quit":
                        return []
                    raise Error(f"no connection to sQLux ({SOCK}: {e}) - start it first: make mcp "
                                "[PROG=name] [MCP_HIDDEN=1] in the kit")
        if not out or out[0] != "ok":
            raise Error(out[0][4:] if out and out[0].startswith("err") else f"answer {out!r}")
        return out[1:]

    def kv(self, lines):
        return dict(ln.split(" ", 1) for ln in lines if " " in ln)

    def status_d(self):
        return self.kv(self.q("status"))

    def stopped(self):
        return self.status_d()["state"] == "stopped"

    def regs_d(self):
        return {k: int(v, 16) for k, v in self.kv(self.q("regs")).items()}

    def mem(self, addr, n):
        out = b""
        while n > 0:
            k = min(n, 0x8000)
            h = self.q(f"peek {addr:x} {k:x}")[0]
            out += bytes(0 if h[i:i + 2] == "--" else int(h[i:i + 2], 16) for i in range(0, len(h), 2))
            addr += k
            n -= k
        return out

    def long(self, addr):
        return int.from_bytes(self.mem(addr, 4), "big")

    def sysvars(self):
        return 0x28000          # Minerva and JS both keep them there

    # ---- addresses and symbols
    def addr(self, a, regs=None):
        if isinstance(a, int):
            return a
        s = str(a).strip().replace(" ", "")
        total, sign = 0, 1
        for tok in re.findall(r"[+-]|[^+-]+", s):
            if tok in "+-":
                sign = 1 if tok == "+" else -1
                continue
            t = tok.lower()
            if re.fullmatch(r"\$[0-9a-f]+", t):
                v = int(t[1:], 16)
            elif re.fullmatch(r"0x[0-9a-f]+", t):
                v = int(t, 16)
            elif re.fullmatch(r"[0-9]+", t):
                v = int(t)
            elif t in REGS:
                regs = regs or self.regs_d()
                v = regs[t]
            elif tok.upper() in self.syms:
                v = self.syms[tok.upper()]
            else:
                raise Error(f"unknown address {tok!r} (hex $.. / 0x.., decimal, register, symbol)"
                            + ("" if self.syms else " - no symbols loaded"))
            total += sign * v
        return total & 0xFFFFFFFF

    def name(self, a):
        if a in self.names:
            return self.names[a]
        return None

    def near(self, a):
        """'NAME+off' for an address inside the program, else None"""
        best = None
        for n, v in self.syms.items():
            if v <= a and a - v < 0x1000 and (best is None or v > best[1]):
                best = (n, v)
        if not best:
            return None
        return best[0] if best[1] == a else f"{best[0]}+${a - best[1]:X}"

    def load_map(self, path, base):
        syms = {}
        for line in open(path, errors="replace"):
            m = re.match(r"(\S+)\s+([0-9A-Fa-f]{8})\*?\s+(TEXT|DATA|UDATA|BSS)\b", line)
            if m:
                syms[m[1].upper()] = base + int(m[2], 16)
        if not syms:
            raise Error(f"no symbols in {path} (link with qcc -ms: qld's map with symbols)")
        self.syms = syms
        self.names = {}
        for n, v in sorted(syms.items()):
            self.names.setdefault(v, n)
        self.symnote = f"{len(syms)} symbols from {path} at ${base:X}"
        return self.symnote

    # ---- QDOS jobs
    def jobs(self):
        sv = self.sysvars()
        bas, top = self.long(sv + SV_JBBAS), self.long(sv + SV_JBTOP)
        if not (sv < bas < top <= bas + 4 * 256):
            raise Error(f"no job table (SV_JBBAS ${bas:X}, SV_JBTOP ${top:X})")
        out = []
        for i, p in enumerate(range(bas, top, 4)):
            h = self.long(p)
            if h & 0x80000000 or h == 0:
                out.append({"slot": i, "table": p, "header": None})
                continue
            hd = self.mem(h, JOB_HEADER + 32)
            code = h + JOB_HEADER
            name = ""
            if hd[JOB_HEADER + 6:JOB_HEADER + 8] == b"\x4a\xfb":
                n = int.from_bytes(hd[JOB_HEADER + 8:JOB_HEADER + 10], "big")
                name = self.mem(code + 10, min(n, 48)).decode("latin-1")
            tag = int.from_bytes(hd[0x10:0x12], "big")
            out.append({"slot": i, "table": p, "header": h, "id": tag << 16 | i, "code": code,
                        "start": int.from_bytes(hd[4:8], "big"), "owner": int.from_bytes(hd[8:12], "big"),
                        "priority": hd[0x13], "status": int.from_bytes(hd[0x14:0x16], "big", signed=True),
                        "pc": int.from_bytes(hd[0x62:0x66], "big"), "name": name})
        return out

    # ---- running and stopping
    def report(self, st=None):
        st = st or self.status_d()
        r = {"state": st["state"], "reason": st["reason"], "pc": f"${int(st['pc'], 16):06X}",
             "frames": int(st["frames"])}
        m = re.search(r"\bwatch\b.*?\$?([0-9a-fA-F]{5,8})", st["reason"])
        v = m and ql_chips.VARS.get(int(m[1], 16) - self.sysvars())
        if v:
            r["watch"] = f"{v[0]} (${int(m[1], 16):06X}) has changed"
        elif m:
            r["watch"] = f"${int(m[1], 16):06X} has changed"
        by = m and re.search(r"by the instruction at \$([0-9A-F]+)", st["reason"])
        if by:
            r["watch"] += f", by the instruction at ${by[1]}"
        if st["cpu"] != "runs":
            r["cpu"] = st["cpu"]
        if st["state"] == "stopped":
            pc = int(st["pc"], 16)
            r["instruction"] = self.disasm(pc, 1)[0]
            n = self.near(pc)
            if n:
                r["at"] = n
        return json.dumps(r, indent=1)

    def wait_stop(self, ms):
        lines = self.q(f"wait {int(ms)}", timeout=ms / 1000 + 10)
        return self.kv(lines)

    def ensure_running(self):
        if self.stopped():
            self.q("cont")

    def disasm(self, addr, count):
        start = addr
        buf = self.mem(addr, count * 10 + 10)

        def rd(a):
            i = a - start
            return buf[i] if 0 <= i < len(buf) else self.mem(a, 1)[0]

        def sym(a):
            n = self.name(a)
            return n.lower() if n else None
        out = []
        for _ in range(count):
            text, n = dis(rd, addr, sym)
            raw = " ".join(f"{rd(addr + i):02X}{rd(addr + i + 1):02X}" for i in range(0, n, 2))
            lab = self.name(addr)
            out.append(f"{addr:06X}  {raw:<20} {text}" + (f"   ; {lab.lower()}" if lab else ""))
            addr += n
        return out

    # ---- tools
    def t_status(self):
        r = json.loads(self.report())
        r["breakpoints"] = self.q("bp list")
        if self.symnote:
            r["symbols"] = self.symnote
        return json.dumps(r, indent=1)

    def t_screenshot(self, path=None):
        p = os.path.abspath(path) if path else os.path.join(DIR, "screen.png")
        self.q(f"shot {p}")
        with open(p, "rb") as f:
            data = base64.b64encode(f.read()).decode()
        return [{"type": "image", "data": data, "mimeType": "image/png"},
                {"type": "text", "text": f"saved as {p}"}]

    def keys(self, script, wait=True):
        self.ensure_running()
        self.q("keys " + script)
        if not wait:
            return
        time.sleep(0.05)
        end = time.time() + 60
        while time.time() < end:
            if self.q("keysbusy")[0] == "0":
                return
            if self.stopped():
                raise Error("stopped while typing: " + self.report())
            time.sleep(0.05)
        raise Error("keys still being typed after 60 s")

    def t_type_text(self, text):
        parts = []
        for i, chunk in enumerate(text.replace("\r\n", "\n").split("\n")):
            if i:
                parts.append("key RETURN")
            if chunk:
                parts.append("type " + chunk.replace(";", "\\;"))
        self.keys("; ".join(parts))
        return f"typed {len(text)} characters"

    def t_press_key(self, key):
        k = key.strip()
        if not k:
            raise Error("which key?")
        self.keys("key " + k.upper().replace("CONTROL+", "CTRL+") if len(k) > 1 else "key " + k)
        return f"pressed {key}"

    def t_run_frames(self, frames=50):
        self.q(f"frames {int(frames)}")
        st = self.wait_stop(int(frames) * 20 * 3 + 2000)
        return self.report(st)

    def t_wait_for_stop(self, timeout_ms=10000):
        return self.report(self.wait_stop(timeout_ms))

    def t_continue(self, show=True):
        self.q("cont")
        return "running"

    def t_pause(self):
        if not self.stopped():      # a pause asked for while it stands still would stop the next continue
            self.q("pause")
        return self.report()

    def t_step(self, count=1, over=False):
        if over:
            regs = self.regs_d()
            pc = regs["pc"]
            text, n = dis(lambda a: self.mem(a, 1)[0], pc)
            if re.match(r"(bsr|jsr|trap|db)", text):
                nxt = pc + n
                had = f"bp {nxt:06x}" in self.q("bp list")
                if not had:
                    self.q(f"bp add {nxt:x}")
                self.q("cont")
                st = self.wait_stop(5000)
                if not had:
                    self.q(f"bp del {nxt:x}")
                if st["state"] != "stopped":
                    self.q("pause")
                    return "the call did not return within 5 s - paused:\n" + self.report()
                return self.report()
        self.q(f"step {int(count)}", timeout=15)
        return self.report()

    def t_registers(self):
        r = self.regs_d()
        sr = r["sr"]
        flags = "".join(c if sr >> b & 1 else "-" for c, b in (("T", 15), ("S", 13), ("X", 4), ("N", 3),
                                                                 ("Z", 2), ("V", 1), ("C", 0)))
        out = ["  ".join(f"d{i}={r[f'd{i}']:08X}" for i in range(4)),
               "  ".join(f"d{i}={r[f'd{i}']:08X}" for i in range(4, 8)),
               "  ".join(f"a{i}={r[f'a{i}']:08X}" for i in range(4)),
               "  ".join(f"a{i}={r[f'a{i}']:08X}" for i in range(4, 8)),
               f"usp={r['usp']:08X}  ssp={r['ssp']:08X}  sr={sr:04X} {flags} (int mask {sr >> 8 & 7})",
               "pc=" + self.disasm(r["pc"], 1)[0]]
        n = self.near(r["pc"])
        if n:
            out.append(f"at {n}")
        return "\n".join(out)

    def t_set_register(self, name, value):
        n = name.lower()
        if name.upper() in FLAGS:
            v, bit = self.addr(value), 1 << FLAGS[name.upper()]
            if v not in (0, 1):
                raise Error(f"{name} is a flag: 0 or 1")
            sr = self.regs_d()["sr"]
            self.q(f"setreg sr {sr | bit if v else sr & ~bit:x}")
            return self.t_registers()
        if n not in REGS:
            raise Error(f"registers: {', '.join(REGS)}, flags: {' '.join(FLAGS)}")
        if n == "pc" and self.addr(value) & 1:
            raise Error("pc: an even address, please")
        self.q(f"setreg {n} {self.addr(value):x}")
        return self.t_registers()

    def t_read_memory(self, addr, length=64):
        a = self.addr(addr)
        data = self.mem(a, int(length))
        out = []
        for i in range(0, len(data), 16):
            chunk = data[i:i + 16]
            hx = " ".join(f"{b:02X}" for b in chunk)
            asc = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
            out.append(f"{a + i:06X}  {hx:<47}  {asc}")
        if any(0x18000 <= a + i < 0x1C000 for i in range(len(data))):
            out.append("(the I/O area $18000-$1BFFF reads as 00 here: reading it has side effects)")
        return "\n".join(out)

    # ---- the whole QL in a file: sQLux's state (tools/qlmcp.c) and a checksum
    WHOLE = b"\nRETROWORKBENCH-QL-STATE "

    def state_q(self, line):
        """A freeze or restore needs the QL stopped; it goes on afterwards if it was running."""
        ran = not self.stopped()
        if ran:
            self.q("pause")
        try:
            self.q(line)
        except Error as e:
            if "unknown command" in str(e):
                raise Error("this sQLux is older than freeze and restore: tools/setup-linux.sh sqlux (macOS: "
                            "tools/setup-macos.sh sqlux) builds it again")
            raise
        finally:
            if ran:
                self.q("cont")

    def state_file(self, path):
        path = os.path.abspath(path or os.path.join(DIR, "freeze.qlstate"))
        if "\n" in path:
            raise Error("path: one line")
        return path

    def t_freeze(self, path=None):
        path, tmp = self.state_file(path), os.path.join(DIR, "save.raw")
        self.state_q(f"save {tmp}")
        with open(tmp, "rb") as f:
            d = f.read()
        os.unlink(tmp)
        with open(path + ".tmp", "wb") as f:
            f.write(d + self.WHOLE + hashlib.sha256(d).hexdigest().encode() + b"\n")
        os.replace(path + ".tmp", path)
        return json.dumps(dict(json.loads(self.report()), saved=path, bytes=os.path.getsize(path)))

    def t_restore(self, path=None):
        path = self.state_file(path)
        try:
            with open(path, "rb") as f:
                d = f.read()
        except OSError:
            raise Error(f"{path} is no file: freeze first")
        d, mark, sum_ = d.rpartition(self.WHOLE)
        if not mark or hashlib.sha256(d).hexdigest().encode() + b"\n" != sum_:
            raise Error(f"{path} is no whole state file of this kit's QL")
        tmp = os.path.join(DIR, "load.raw")
        with open(tmp, "wb") as f:
            f.write(d)
        try:
            self.state_q(f"load {tmp}")
        finally:
            os.unlink(tmp)
        return json.dumps(dict(json.loads(self.report()), restored=path))

    def t_write_memory(self, addr, data):
        a = self.addr(addr)
        h = re.sub(r"[\s,$]|0x", "", data)
        if len(h) % 2 or not re.fullmatch(r"[0-9a-fA-F]*", h):
            raise Error("data: hex bytes, e.g. '4e71 4e71'")
        n = self.q(f"poke {a:x} {h}")[0]
        return f"{n} at ${a:06X}"

    def t_chips(self):
        b = self.sysvars()
        return json.dumps({"state": self.status_d()["state"], "chips": ql_chips.chips(b, self.mem(b, 0xB0))})

    def t_disassemble(self, addr=None, count=16):
        a = self.addr(addr) if addr is not None else self.regs_d()["pc"]
        return "\n".join(self.disasm(a, int(count)))

    def watched(self, watch, size):
        """Where to watch and how many bytes. "write:ADDR" is the form of the kits' other servers: without a size
        it takes 4 bytes (an int of C68; its low byte, which changes most, is the last one), at an odd address 1."""
        m = re.match(r"\s*(read|write|access)\s*:(.*)$", str(watch), re.I | re.S)
        if m and m[1].lower() != "write":
            raise Error(f"{m[1].lower()}: the QL stops only when a value in memory changes, not when it is read: use write:{m[2].strip()}")
        two = re.fullmatch(r"(.+)-(\$[0-9a-fA-F]+)", m[2].strip()) if m else None      # $2808C-$2808D: a value of two bytes
        a = self.addr(two[1] if two else m[2] if m else watch)
        if two:
            n = self.addr(two[2]) - a + 1
            if n not in (1, 2, 4):
                raise Error("watch: a range of 1, 2 or 4 bytes, its first address first")
            return a, n
        known = ql_chips.VARS.get(a - self.sysvars())
        if m and size is None and known:
            return a, known[1]
        return a, int(size) if size is not None else 4 if m and a % 2 == 0 else 1

    def t_breakpoint(self, action="list", addr=None, watch=None, size=None):
        if action == "add":
            if watch is not None:
                a, n = self.watched(watch, size)
                self.q(f"watch add {a:x} {n}")
            elif addr is not None:
                self.q(f"bp add {self.addr(addr):x}")
            else:
                raise Error("add: addr (breakpoint) or watch (stop when the memory changes; size 1/2/4)")
        elif action in ("del", "delete", "remove"):
            if watch is not None:
                self.q(f"watch del {self.watched(watch, size)[0]:x}")
            elif addr is not None:
                self.q(f"bp del {self.addr(addr):x}")
            else:
                raise Error("del: addr or watch")
        elif action == "clear":
            self.q("bp clear")
            self.q("watch clear")
        elif action != "list":
            raise Error("action: add, del, clear, list")
        out = []
        for ln in self.q("bp list"):
            kind, a = ln.split()[:2]
            a = int(a, 16)
            n = self.near(a)
            out.append(f"{kind} ${a:06X}" + (f" ({ln.split()[2]} bytes)" if kind == "watch" else "")
                       + (f"  {n}" if n else ""))
        return "\n".join(out) or "none"

    def t_jobs(self):
        out = []
        for j in self.jobs():
            if j["header"] is None:
                continue
            name = j["name"] or ("SuperBASIC" if j["slot"] == 0 else "?")
            out.append(f"job {j['slot']} (id ${j['id']:X}) {name:<16} code ${j['code']:06X}  "
                       f"pc ${j['pc']:06X}  priority {j['priority']}  status {j['status']}  "
                       f"owner ${j['owner']:X}")
        return "\n".join(out) or "no jobs"

    def find_job(self, name):
        """the job of program NAME: its QDOS name, or its code is the program file in WIN1_ (C68's start
        renames every job to C_Program and relocates absolute addresses: compared are the branch at the
        start and the bytes after the name field, $28-$3F - position-independent in C68's startup)"""
        head = b""
        win1 = self.session().get("win1")
        if win1 and os.path.isfile(os.path.join(win1, name)):
            with open(os.path.join(win1, name), "rb") as f:
                head = f.read(64)
        for j in self.jobs():
            if j["header"] is None:
                continue
            if j["name"].lower() == name.lower():
                return j
            if len(head) >= 64:
                m = self.mem(j["code"], 64)
                if m[:6] == head[:6] and m[0x28:0x40] == head[0x28:0x40]:
                    return j
        return None

    def t_load_symbols(self, path=None, base=None, job=None):
        if path is None:
            prog = self.session_prog()
            if not prog:
                raise Error("path: qld's map (NAME.MAP, link with qcc -ms)")
            path = os.path.join(self.session()["win1"], prog + ".MAP")
            job = job or prog
        if base is None:
            j = self.find_job(job or os.path.splitext(os.path.basename(path))[0])
            if not j:
                raise Error("base: where the program is loaded - no such job running (see jobs)")
            base = j["code"]
        return self.load_map(path, self.addr(base))

    def session(self):
        try:
            with open(os.path.join(DIR, "session.json")) as f:
                return json.load(f)
        except OSError:
            return {}

    def session_prog(self):
        return self.session().get("prog") or None

    def t_start_program(self, name=None, args=None, break_at="_MAIN"):
        name = name or self.session_prog()
        if not name:
            raise Error("name: the program in WIN1_ (or make mcp PROG=name)")
        win1 = self.session().get("win1", "")
        if win1 and not os.path.exists(os.path.join(win1, name)):
            raise Error(f"{name} is not in WIN1_ ({win1})")
        self.ensure_running()
        self.q("pause")
        if self.find_job(name):
            self.q("cont")
            raise Error(f"{name} is already running (jobs) - end it first")
        # QDOS puts a new job into the first free slot of the job table, or the next one after them:
        # a watch there stops as soon as the job exists, before its code is loaded and run
        js = self.jobs()
        free = [j for j in js if j["header"] is None]
        slot = free[0]["table"] if free else js[-1]["table"] + 4
        self.q(f"watch add {slot:x} 4")
        self.q("cont")
        cmd = f"EXEC_W win1_{name}" + (f";'{args}'" if args else "")
        try:
            self.keys("type " + cmd.replace(";", "\\;") + "; key RETURN", wait=False)
            st = self.wait_stop(10000)
        finally:
            self.q(f"watch del {slot:x}")
        if st["state"] != "stopped" or not st["reason"].startswith("watch"):
            raise Error(f"the job did not start ({st['reason']}) - " + self.report())
        header = self.long(slot)
        code = header + JOB_HEADER
        notes = [f"typed {cmd}", f"job header ${header:06X}, code ${code:06X}"]
        mp = os.path.join(win1, name + ".MAP")
        self.syms, self.names, self.symnote = {}, {}, None
        if os.path.exists(mp):
            try:
                notes.append(self.load_map(mp, code))
            except Error as e:
                notes.append(str(e))
        stop = code
        if break_at:
            try:
                stop = self.addr(break_at)
            except Error:
                notes.append(f"no {break_at}: stopped at the program's first instruction")
        self.q(f"bp add {stop:x}")
        self.q("cont")
        st = self.wait_stop(15000)
        self.q(f"bp del {stop:x}")
        if st["state"] != "stopped":
            self.q("pause")
            notes.append(f"did not reach ${stop:06X} in 15 s")
        r = json.loads(self.report())
        r["notes"] = notes
        return json.dumps(r, indent=1)

    def t_reset(self):
        self.q("reset")
        self.syms, self.names, self.symnote = {}, {}, None
        return "reset - QDOS starts again (about 2 s)"

    def t_quit(self):
        self.q("quit")
        return "sQLux closed"


ADDR = {"type": "string", "description": "$hex, 0xhex, decimal, register (a6) or symbol, with +/- offsets"}
TOOLS = [
    ("status", "State (running or stopped, why, where), frames, breakpoints, symbols.", {}),
    ("screenshot", "A PNG of the QL screen.", {"path": {"type": "string", "description": "also save it here"}}),
    ("type_text", "Type text on the QL keyboard (US layout; \\n = ENTER), e.g. a SuperBASIC line. "
                  "Waits until typed (4 frames a key).", {"text": {"type": "string"}}, ["text"]),
    ("press_key", "Press one key: a character, RETURN SPACE ESC TAB UP DOWN LEFT RIGHT F1-F5 BACKSPACE, "
                  "or with CTRL+/ALT+/SHIFT+ (e.g. CTRL+SPACE = break, ALT+RETURN, CTRL+C).",
     {"key": {"type": "string"}}, ["key"]),
    ("run_frames", "Run N frames (50 = 1 s of QL time), then stop.", {"frames": {"type": "integer"}}),
    ("wait_for_stop", "Wait until a breakpoint or watch stops the QL.", {"timeout_ms": {"type": "integer"}}),
    ("continue", "Let the stopped QL run on.", {}),
    ("pause", "Stop the QL between two instructions.", {}),
    ("step", "Execute instructions while stopped (over: a bsr/jsr/trap/dbcc runs to the next instruction).",
     {"count": {"type": "integer"}, "over": {"type": "boolean"}}),
    ("registers", "The 68008 registers and the next instruction.", {}),
    ("chips", "What QDOS has written into the ZX8301 and ZX8302, with its meaning (JSON): picture, interrupts, network, keyboard, "
              "from its system variables. The chips themselves are not read; the serial speed and the sound are sQLux's own.", {}),
    ("set_register", "Set d0-d7, a0-a7, usp, ssp, sr, pc or a flag C V Z N X (while stopped).",
     {"name": {"type": "string", "enum": [*REGS, *FLAGS]}, "value": ADDR}, ["name", "value"]),
    ("read_memory", "A hex dump (the I/O area $18000-$1BFFF is not read).",
     {"addr": ADDR, "length": {"type": "integer", "description": "bytes (64)"}}, ["addr"]),
    ("write_memory", "Write bytes into RAM (or ROM).",
     {"addr": ADDR, "data": {"type": "string", "description": "hex, e.g. '4e71 4e71'"}}, ["addr", "data"]),
    ("freeze", "Save the whole QL in a file: memory, registers, screen mode, interrupts. It stays running or stopped as it is. "
               "Not in it: the files on WIN1_ and what is at the other end of the serial line.",
     {"path": {"type": "string", "description": "full path (default: the kit's build/mcp/freeze.qlstate)"}}),
    ("restore", "Bring back what freeze saved, also in a sQLux started later. Breakpoints stay as they are now. Refused when a file or "
                "SER was open then and is closed now.",
     {"path": {"type": "string", "description": "the file freeze wrote"}}),
    ("disassemble", "Disassemble 68000 code (default: at the PC), with symbol names.",
     {"addr": ADDR, "count": {"type": "integer"}}),
    ("breakpoint", "Breakpoints and watches: add/del with addr (stop before the instruction there) or with watch "
                   "(stop after an instruction changed the byte/word/long there; size 1/2/4, default 1), "
                   "also written write:ADDR (default size 4, at an odd address 1); clear; list.",
     {"action": {"type": "string", "enum": ["add", "del", "clear", "list"]}, "addr": ADDR,
      "watch": {"type": "string", "description": "an address as in addr, or write:ADDR, write:FIRST-LAST (1, 2 or 4 bytes)"},
      "size": {"type": "integer"}}),
    ("jobs", "The QDOS jobs: name, where their code is, their saved PC, priority.", {}),
    ("load_symbols", "Load qld's map with symbols (link with qcc -ms: NAME.MAP) for a running program. "
                     "Without arguments: make mcp's PROG. base: where it is loaded (default: its job's code).",
     {"path": {"type": "string"}, "base": ADDR, "job": {"type": "string"}}),
    ("start_program", "Run a program from WIN1_ (EXEC_W win1_NAME, default make mcp's PROG) and stop at "
                      "break_at (default _MAIN; '' = its first instruction). Loads NAME.MAP from WIN1_.",
     {"name": {"type": "string"}, "args": {"type": "string"}, "break_at": {"type": "string"}}),
    ("reset", "Reset the QL.", {}),
    ("quit", "Close sQLux.", {}),
]


def tool_list():
    out = []
    for t in TOOLS:
        schema = {"type": "object", "properties": t[2]}
        if len(t) > 3:
            schema["required"] = t[3]
        out.append({"name": t[0], "description": t[1], "inputSchema": schema})
    return out


def main():
    s = Session()
    for line in sys.stdin:
        try:
            msg = json.loads(line)
        except ValueError:
            continue
        mid, method = msg.get("id"), msg.get("method")
        if mid is None:
            continue
        if method == "initialize":
            res = {"protocolVersion": msg.get("params", {}).get("protocolVersion", PROTO),
                   "capabilities": {"tools": {}},
                   "serverInfo": {"name": "ql", "version": "0.1"},
                   "instructions": "Sinclair QL in sQLux (Minerva 1.98, WIN1_ = the program folder). "
                                   "Start sQLux first: make mcp [PROG=name] [MCP_HIDDEN=1] in the kit."}
        elif method == "tools/list":
            res = {"tools": tool_list()}
        elif method == "tools/call":
            p = msg.get("params", {})
            fn = getattr(s, "t_" + p.get("name", ""), None)
            try:
                if fn is None:
                    raise Error(f"unknown tool {p.get('name')}")
                r = fn(**(p.get("arguments") or {}))
                content = r if isinstance(r, list) else [{"type": "text", "text": r}]
                res = {"content": content}
            except Error as e:
                res = {"content": [{"type": "text", "text": str(e)}], "isError": True}
            except Exception as e:      # a tool must not end the server
                res = {"content": [{"type": "text", "text": f"{type(e).__name__}: {e}"}], "isError": True}
        elif method == "ping":
            res = {}
        else:
            print(json.dumps({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": method}}),
                  flush=True)
            continue
        print(json.dumps({"jsonrpc": "2.0", "id": mid, "result": res}), flush=True)


if __name__ == "__main__":
    main()
