"""A stand-in for the Grid's runtime, wired to the real host, for Canyon's tests.

The six profiles in grid/profiles are loaded as they are (their event blocks and the helper file
inside them) into six Lua machines that behave as far as these profiles can tell like six modules:
Setup order, element registers, two's-complement encoders, momentary buttons, potmeters whose
value register can be written without moving the cap, one-shot timers (which fire when the rig's
clock next moves, so a coarse clock is a late timer), page loads that let go of held buttons
through the old page, SysEx in as a lowercase hex string, LED registers and a record of every
light set, page-local require, plain MIDI out. In firmware mode the helper meets what it meets on a module: only the
compact names, an element count that takes in System, no LED on System, SysEx unheard until it is
asked for. What the modules send goes to build/canyon-gridbench, which is Canyon's real Grid host
and real engine; what the host sends goes to every module, as the Grid passes it round.

The runtime model is SF-000's (its controllers/grid/tests/gridsim.py, written from Grid Twin's
RUNTIME.md and checked there against a firmware 1.5.8 API model), with plain MIDI added. It is a
model: passing here is not passing on a module. Needs lupa (pip install lupa).
"""
import json
import os
import re
import subprocess

from lupa import lua54

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))

MOCK = r"""
local N, PAGE, X, Y, ROT, HOST_out, HOST_timer, HOST_page, HOST_plain, FIRMWARE, NO_PLAIN, HOST_led = ...
element = {}
local E = {}
E.__index = E
LED = {}
for i = 0, N do
  element[i] = setmetatable({idx = i, ev = 0, emode = 0, evel = 0, esens = 100,
    bv = 0, bmin = 0, bmax = 127, bmode = 0, bstate = 0,
    pv = 0, pmin = 0, pmax = 127, pres = 7, pstate = 0, fb = nil}, E)
  LED[i] = {[0] = {r=0,g=0,b=0,ph=0,rate=0,typ=0,to=0}, {r=0,g=0,b=0,ph=0,rate=0,typ=0,to=0}, {r=0,g=0,b=0,ph=0,rate=0,typ=0,to=0}}
end
element[255] = element[N]
local ELEMS = element
local function reg(name, field)
  E[name] = function(self, v) if v ~= nil then self[field] = v end return self[field] end
end
reg("encoder_value", "ev") reg("encoder_mode", "emode") reg("encoder_velocity", "evel") reg("encoder_sensitivity", "esens")
reg("button_value", "bv") reg("button_min", "bmin") reg("button_max", "bmax") reg("button_mode", "bmode")
reg("potmeter_min", "pmin") reg("potmeter_max", "pmax") reg("potmeter_resolution", "pres")
function E:element_index() return self.idx end
function E:led_index() return self.idx end
function E:button_state() return self.bstate end
function E:potmeter_state() return self.pstate end
function E:potmeter_value(v)
  if v ~= nil then
    assert(math.type(v) == "integer" and v >= 0 and v <= 127, "potmeter_value: bad value")
    self.pv = v self.fb = v self.written = (self.written or 0) + 1 return v
  end
  return self.pv
end
function element_count() return N end
function page_current() return PAGE end
function page_next() return (PAGE + 1) % 4 end
function page_load(i) HOST_page(i) end
function module_rotation() return ROT end
function module_position_x() return X end
function module_position_y() return Y end
function timer_start(i, ms) assert(math.type(i) == "integer" and i >= 0 and i <= N, "timer index out of range") HOST_timer(i, ms) end
local function L(a, l)
  assert(LED[a] ~= nil, "bad LED address") assert(LED[a][l] ~= nil, "bad LED layer") return LED[a][l]
end
local function byte(v) assert(math.type(v) == "integer" and v >= 0 and v <= 255, "LED value out of range") return v end
function led_color(a, l, r, g, b) local x = L(a, l) x.r, x.g, x.b = byte(r), byte(g), byte(b) end
function led_value(a, l, v) L(a, l).ph = byte(v) end
function led_animation_phase_rate_type(a, l, ph, rate, typ)
  local x = L(a, l) x.ph, x.rate, x.typ = byte(ph), rate, typ
  assert(typ >= 0 and typ <= 3, "bad LED shape")
  if l == 1 then HOST_led(a, x.r, x.g, x.b, x.ph, rate) end
end
function led_timeout(a, l, t) assert(t >= 0 and t <= 65535) L(a, l).to = t end
function midi_sysex_send(...)
  local t = {...}
  assert(#t >= 3 and t[1] == 240 and t[#t] == 247 and #t <= 4096, "midi_sysex_send: not a complete SysEx")
  for i = 2, #t - 1 do assert(math.type(t[i]) == "integer" and t[i] >= 0 and t[i] <= 127, "midi_sysex_send: data byte above 127") end
  HOST_out(t)
end
function midi_send(ch, cmd, p1, p2)
  for _, v in ipairs({ch, cmd, p1, p2}) do assert(math.type(v) == "integer", "midi_send: not an integer") end
  assert(ch >= 0 and ch <= 15, "midi_send: channel out of range")
  assert(cmd >= 128 and cmd <= 255, "midi_send: command out of range")
  assert(p1 >= 0 and p1 <= 127 and p2 >= 0 and p2 <= 127, "midi_send: parameter out of range")
  HOST_plain(ch, cmd, p1, p2)
end
if NO_PLAIN then midi_send = nil end
io, os, debug, coroutine, dofile, loadfile = nil, nil, nil, nil, nil, nil
FILES = {}
function require(path)
  local name = path:match("^/(%x%x)/(.+)$")
  local pg = path:match("^/(%x%x)/")
  if pg ~= nil then
    assert(tonumber(pg, 16) == PAGE, "cross-page require")
    name = path:sub(5)
  else
    name = path
  end
  name = name:gsub("%.lua$", "")
  if package.loaded[path] ~= nil then return package.loaded[path] end
  local src = FILES[name]
  assert(src ~= nil, "require: no file " .. path)
  local f = assert(load(src, "=" .. name))
  local m = f()
  package.loaded[path] = m
  return m
end
EV = {}
function compile(e, ev, code)
  EV[e] = EV[e] or {}
  EV[e][ev] = assert(load("local self = ... " .. code, "=e" .. e .. "/" .. ev))
end
function fire(e, ev)
  local f = EV[e] and EV[e][ev]
  if f then f(ELEMS[e]) end
end
RXMODE = {[0] = 0, 0, 0, 0}
function rx_mode(t, m) if m == nil then return RXMODE[t] end RXMODE[t] = m end
function rx(hex)
  -- (on the firmware SysEx from the host is heard only once SysEx is set to be handled: rx_mode(1, 3))
  if FIRMWARE and (RXMODE[1] & 2) == 0 then return end
  local s = ELEMS[N]
  if s.sysexrx_cb then s.sysexrx_cb(s, {13}, hex) end
end
-- Firmware as a helper file meets it: only the compact names (event code is compressed to them by the
-- Editor, a file is not), an element count that takes in System, and no LED on System.
if FIRMWARE then
  local G = {element = "ele", element_count = "gec", page_current = "gpc", page_next = "gpn", page_load = "gpl",
             module_rotation = "gmr", module_position_x = "gmx", module_position_y = "gmy", timer_start = "gtt",
             led_color = "glc", led_value = "glp", led_animation_phase_rate_type = "glpfs", led_timeout = "glt",
             midi_sysex_send = "gmss", midi_send = "gms", rx_mode = "grxm"}
  for h, c in pairs(G) do _G[c] = _G[h] _G[h] = nil end
  gec = function() return N + 1 end
  local Mth = {encoder_value = "eva", encoder_mode = "emo", encoder_velocity = "ev0", encoder_sensitivity = "ese",
               button_value = "bva", button_min = "bmi", button_max = "bma", button_mode = "bmo", button_state = "bst",
               potmeter_min = "pmi", potmeter_max = "pma", potmeter_resolution = "pmo", potmeter_state = "pst",
               potmeter_value = "pva", element_index = "ind", led_index = "lix"}
  for h, c in pairs(Mth) do E[c] = E[h] E[h] = nil end
  local lix = E.lix
  E.lix = function(self) assert(self.idx < N, "System has no LED") return lix(self) end
end
"""

# The Editor compresses event code to the firmware's compact names (files it sends as they are).
EDITOR_NAMES = {"page_current": "gpc", "page_next": "gpn", "page_load": "gpl", "encoder_mode": "emo",
                "encoder_velocity": "ev0", "encoder_sensitivity": "ese", "button_mode": "bmo", "button_min": "bmi",
                "button_max": "bma", "potmeter_resolution": "pmo", "potmeter_min": "pmi", "potmeter_max": "pma",
                "element_index": "ind", "encoder_value": "eva", "button_value": "bva", "potmeter_value": "pva"}


def editor_compress(code):
    return re.sub(r"\b(%s)\b" % "|".join(EDITOR_NAMES), lambda m: EDITOR_NAMES[m.group(1)], code)


KINDS = {"EF44": "eeeeffff", "EN16": "e" * 16, "PBF4": "ppppffffbbbb"}


class Fail(AssertionError):
    pass


class Module:
    def __init__(self, rig, role, typ, x, y, firmware, no_plain=False):
        self.rig, self.role, self.typ, self.firmware, self.no_plain = rig, role, typ, firmware, no_plain
        self.kinds = KINDS[typ]
        self.n = len(self.kinds)
        self.x, self.y = x, y
        self.profiles = {}           # page -> profile dict
        self.page = 0
        self.phys = {e: 0.0 for e in range(self.n) if self.kinds[e] in "fp"}
        self.plog = {e: 0 for e in self.phys}
        self.pressed = set()
        self.lua = None
        self.timers = {}             # element -> deadline in ms (System's: the heartbeat; a control's: its GAP)
        self.pending_page = None
        self.errors = []

    # -------------------------------------------------------------------------- VM
    def activate(self, page):
        prof = self.profiles.get(page)
        self.page = page
        self.timers = {}
        if prof is None:
            self.lua = None
            return
        rt = lua54.LuaRuntime(unpack_returned_tuples=True)
        out = lambda t: self.rig.emit(self.role, [int(v) for v in t.values()])
        plain = lambda ch, cmd, p1, p2: self.rig.plain(self.role, int(ch), int(cmd), int(p1), int(p2))

        def timer(i, ms):
            if not (0 <= ms <= 3600000):
                raise Fail("timer_start out of range")
            if ms == 0:
                self.timers.pop(int(i), None)
            else:
                self.timers[int(i)] = self.rig.now + ms

        def page_req(i):
            self.pending_page = int(i)

        led = lambda a, r, g, b, ph, rate: self.rig.led_log.append((self.rig.now, self.role, int(a), (int(r), int(g), int(b)), int(ph), int(rate)))
        rt.execute(MOCK, self.n, page, self.x, self.y, 0, out, timer, page_req, plain, self.firmware, self.no_plain, led)
        g = rt.globals()
        for f in prof.get("files", []):
            name = f["name"][:-4] if f["name"].endswith(".lua") else f["name"]
            g.FILES[name] = f["content"]
            rt.execute("local s = ... assert(load(s))", f["content"])          # syntax check
        for c in prof["configs"]:
            e = self.n if c["controlElementNumber"] == 255 else c["controlElementNumber"]
            for ev in c["events"]:
                g.compile(e, ev["event"], editor_compress(ev["config"]) if self.firmware else ev["config"])
        self.lua = rt
        # caps and registers carry over from the physical module
        for e in range(self.n):
            el = g.ele[e] if self.firmware else g.element[e]
            if e in self.phys:
                el.pstate = self.plog[e]
                el.pv = self.plog[e]
        g.fire(self.n, 0)
        for e in range(self.n):
            g.fire(e, 0)
        self.after()

    def after(self):
        """Pending page loads, run once the callback that asked has finished."""
        while self.pending_page is not None:
            p = self.pending_page
            self.pending_page = None
            for e in sorted(self.pressed):
                self.pressed.discard(e)
                self._button_event(e, False)
            self.activate(p)

    def call(self, e, ev):
        if self.lua is not None:
            self.lua.globals().fire(e, ev)
        self.after()

    # ---------------------------------------------------------------------- gestures
    def el(self, e):
        g = self.lua.globals()
        return g.ele[e] if self.firmware else g.element[e]

    def encoder(self, e, delta):
        if self.kinds[e] != "e":
            raise Fail("not an encoder")
        for _ in range(abs(delta)):
            if self.lua is None:
                return
            el = self.el(e)
            mode = el.emode
            if mode == 2:
                el.ev = 1 if delta > 0 else 127
            elif mode == 1:
                el.ev = 65 if delta > 0 else 63
            else:
                el.ev = max(0, min(127, el.ev + (1 if delta > 0 else -1)))
            self.call(e, 2)
            if self.lua is not None and mode in (1, 2):
                self.el(e).ev = 64 if mode == 1 else 0

    def _button_event(self, e, down):
        if self.lua is None:
            return
        el = self.el(e)
        el.bv = el.bmax if down else el.bmin
        el.bstate = 127 if down else 0
        self.lua.globals().fire(e, 3)

    def button(self, e, down):
        if self.kinds[e] not in "eb":
            raise Fail("not a button")
        if down == (e in self.pressed):
            return
        if down:
            self.pressed.add(e)
        else:
            self.pressed.discard(e)
        self._button_event(e, down)
        self.after()

    def absolute(self, e, v):
        """Put a fader or pot at a 7-bit place."""
        if self.kinds[e] not in "fp":
            raise Fail("not a pot or fader")
        v = int(v)
        self.phys[e] = v / 127.0
        if self.lua is not None:
            self.el(e).pstate = v
        if v == self.plog[e]:
            return
        self.plog[e] = v
        if self.lua is not None:
            self.el(e).pv = v
        self.call(e, 1)

    def utility(self):
        self.call(self.n, 4)

    def receive(self, data):
        if self.lua is None:
            return
        if data[0] == 0xF0:
            self.lua.globals().rx("".join("%02x" % b for b in data))
        self.after()

    def advance(self, t):
        # every timer due by then, earliest first (a control's GAP, the System's heartbeat)
        while True:
            due = [(d, e) for e, d in self.timers.items() if d <= t]
            if not due:
                return
            d, e = min(due)
            del self.timers[e]
            self.call(e, 6)

    def led(self, e, layer=1):
        x = self.lua.globals().LED[e][layer]
        return {"r": x.r, "g": x.g, "b": x.b, "phase": x.ph, "rate": x.rate, "shape": x.typ, "timeout": x.to}

    def state(self):
        """The helper's own state table (role, ses, admitted, ready ...), or None."""
        if self.lua is None:
            return None
        g = self.lua.globals()
        return g.CY.state() if g.CY is not None else None


class Bench:
    """build/canyon-gridbench: Canyon's Grid host and engine, one line at a time."""

    def __init__(self):
        exe = os.path.join(ROOT, "build", "canyon-gridbench")
        if not os.path.exists(exe):
            raise Fail("build/canyon-gridbench is not built: run ./build_tools.sh")
        self.p = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

    def cmd(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        out = []
        while True:
            s = self.p.stdout.readline()
            if s == "":
                raise Fail("the bench stopped")
            s = s.rstrip("\n")
            if s == "ok":
                return out
            out.append(s)

    def close(self):
        try:
            self.p.stdin.write("quit\n")
            self.p.stdin.flush()
            self.p.wait(timeout=5)
        except Exception:
            self.p.kill()
            self.p.wait()
        self.p.stdin.close()
        self.p.stdout.close()


LAYOUT = [("left EF44", "EF44", 0, 0), ("middle EF44", "EF44", 1, 0), ("right EF44", "EF44", 2, 0),
          ("left EN16", "EN16", 0, -1), ("PBF4", "PBF4", 1, -1), ("right EN16", "EN16", 2, -1)]


class Rig:
    """Six modules with Canyon's profiles on one page, and Canyon on the other end of the cable."""

    def __init__(self, firmware=True, page=3, no_plain=False, origin=(0, 0)):
        self.now = 0                       # ms
        self.bench = Bench()
        self.queue = []                    # what modules have said and the host has not yet heard
        self.sysex_out = []                # every SysEx a module sent: (ms, role, bytes)
        self.plain_out = []                # every plain message: (ms, role, ch, cmd, p1, p2)
        self.host_out = []                 # every frame the host sent: (ms, bytes)
        self.led_log = []                  # every light set on layer 1: (ms, role, element, (r, g, b), value, rate)
        self.canyon_page = page
        # A wire that is not clean (a busy Grid; two ways round to the computer). echo: every message a module sends is
        # heard twice. late: every third SysEx frame a module sends is heard after the one that module sends next.
        self.echo = False
        self.late = False
        self._said = {}                    # by module: how many frames it has sent; the one being held back
        self.mods = {}
        for i, (name, typ, x, y) in enumerate(LAYOUT):
            m = Module(self, i, typ, x - origin[0], y - origin[1], firmware, no_plain)
            with open(os.path.join(ROOT, "grid", "profiles", "Canyon %s.json" % name), encoding="utf-8") as fh:
                m.profiles[page] = json.load(fh)
            if m.profiles[page]["type"] != typ:
                raise Fail("profile for %s on a %s" % (m.profiles[page]["type"], typ))
            self.mods[i] = m

    def close(self):
        self.bench.close()

    # ------------------------------------------------------------------ wiring
    def emit(self, role, data):
        self.sysex_out.append((self.now, role, data))
        if not self.late:
            self.queue.append(("rx", data))
            return
        n, held = self._said.get(role, (0, None))
        if held is not None:
            self.queue.append(("rx", data))
            self.queue.append(("rx", held))
            held = None
        elif n % 3 == 2:
            held = data
        else:
            self.queue.append(("rx", data))
        self._said[role] = (n + 1, held)

    def plain(self, role, ch, cmd, p1, p2):
        self.plain_out.append((self.now, role, ch, cmd, p1, p2))
        self.queue.append(("cc", (ch, cmd, p1, p2)))

    def _host(self, lines):
        """Frames the host has sent go to every module, as the Grid passes them round."""
        for s in lines:
            if s.startswith("tx "):
                data = list(bytes.fromhex(s[3:]))
                self.host_out.append((self.now, data))
                for m in self.mods.values():
                    m.receive(data)

    def drain(self):
        """Everything said is heard, until nobody has anything left to say."""
        for _ in range(64):
            if not self.queue:
                return
            q, self.queue = self.queue, []
            if self.echo:
                q = [x for x in q for _ in (0, 1)]
            for kind, d in q:
                if kind == "rx":
                    self._host(self.bench.cmd("rx " + "".join("%02x" % b for b in d)))
                elif d[1] & 0xF0 == 0xB0:
                    self.bench.cmd("cc %d %d %d" % (d[0], d[2], d[3]))
            self._host(self.bench.cmd("run 0"))
        raise Fail("the modules and the host never stop answering each other")

    def power(self, pages=None):
        """The Grid is switched on: every module starts on the given page (Canyon's unless told)."""
        for i, m in self.mods.items():
            m.activate(self.canyon_page if pages is None else pages)
        self.drain()

    def run(self, ms, slice_ms=5):
        end = self.now + ms
        while self.now < end:
            step = min(slice_ms, end - self.now)
            self.now += step
            for m in self.mods.values():
                m.advance(self.now)
            self.drain()
            self._host(self.bench.cmd("run %d" % step))
            self.drain()

    def do(self, fn):
        """A gesture, and everything that follows from it at once."""
        fn()
        self.drain()

    def to_page(self, page):
        """The side button, pressed as often as it takes: the whole Grid changes page together."""
        for m in self.mods.values():
            while m.page != page:
                if m.lua is None:           # a page with nothing of ours on it: nothing to press through
                    m.activate(page)
                else:
                    m.utility()
        self.drain()

    # ------------------------------------------------------------------ asking the bench
    def get(self, what):
        out = self.bench.cmd("get " + what)
        v = [s for s in out if s.startswith("val ")][0][4:]
        try:
            return float(v) if ("." in v or "e" in v) and not v.startswith("0x") else int(v)
        except ValueError:
            return v

    def said(self):
        return [s[5:] for s in self.bench.cmd("said") if s.startswith("said ")]

    def begin(self):
        self._host(self.bench.cmd("begin"))
        self.drain()

    def end(self):
        self._host(self.bench.cmd("end"))
        self.drain()
