#!/usr/bin/env python3
"""Make Canyon's Grid profiles, and the table the program reads the same wire from.

  grid/profiles/Canyon <module>.json   the six Grid Editor profiles, the helper grid/canyon.lua inside each
  app/GridWire.h                       the program's side: identity, hashes, numbers, test frames

  python3 grid/make.py           write them
  python3 grid/make.py --check   fail if any written file is not what this would make

Each profile carries an instance number of its own, kept in grid/instances.json so the same six
come out every time (delete that file for a fresh set, as for a second Grid). The profiles' shape
is the one SF-000's generator writes, which is the one Grid Editor 1.6.9 and later loads; their
names and ids are Canyon's own, so they sit beside SF-000's in the Editor and replace nothing.
"""
import hashlib
import json
import os
import re
import secrets
import sys
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cywire as W  # noqa: E402

PROTOCOL = 1
PROFILE_REVISION = 2
STAMP = "2026-12-10T00:00:00Z"
EDITOR = {"major": "1", "minor": "6", "patch": "9"}
NS = uuid.UUID("c4a7e0d2-93b5-4f1e-8a66-2d5b7c9e1f30")      # Canyon's own: never an id SF-000's profiles have
MAX_EVENT = 908
TICK_MS, HOST_EXPIRY_MS = 500, 4000

with open(os.path.join(HERE, "canyon.lua"), encoding="utf-8") as _fh:
    HELPER = _fh.read()
# What goes into each profile is the helper without its comment lines: a module has room for 15 KB of it.
LOADED = "\n".join(l for l in HELPER.split("\n") if not l.lstrip().startswith("--"))

# The six modules, as they sit: three EF44 across the top, EN16, PBF4, EN16 below. "index" is the
# role number on the wire; "place" is (row, column) from the top left.
ROLES = [
    {"index": 0, "key": "LEFT_EF44", "module": "EF44", "name": "left EF44", "place": (0, 0),
     "what": "GROUND, KNOCK, SNAP, DUST: WHEN over TAPE"},
    {"index": 1, "key": "MIDDLE_EF44", "module": "EF44", "name": "middle EF44", "place": (0, 1),
     "what": "PULSE, ROOT, SHADE, CYCLE over ENERGY, WEIGHT, LIGHT, TENSION"},
    {"index": 2, "key": "RIGHT_EF44", "module": "EF44", "name": "right EF44", "place": (0, 2),
     "what": "DEEP, BED, LINE, HAZE: WHEN over TAPE"},
    {"index": 3, "key": "LEFT_EN16", "module": "EN16", "name": "left EN16", "place": (1, 0),
     "what": "GROUND, KNOCK, SNAP, DUST: TIME, RETURN, RING, PRESENCE"},
    {"index": 4, "key": "PBF4", "module": "PBF4", "name": "PBF4", "place": (1, 1),
     "what": "FEEL, GEAR, DRIFT, TRAIL; TOUCH, HEAT, SPACE, MEMORY; STRIKE, CHOKE, BACK, KEEP"},
    {"index": 5, "key": "RIGHT_EN16", "module": "EN16", "name": "right EN16", "place": (1, 2),
     "what": "DEEP, BED, LINE, HAZE: TIME, RETURN, RING, PRESENCE"},
]


def role_hash(role):
    h = hashlib.sha256(("canyon-grid|%d|%d|%s|" % (PROTOCOL, PROFILE_REVISION, role["key"])).encode() + HELPER.encode()).digest()
    return int.from_bytes(h[:4], "little") & ((1 << 28) - 1)


# ------------------------------------------------------------------ the helper and this file agree
def check_helper():
    """The numbers the Lua carries are the ones written here; anything else is a mistake caught now."""
    def one(pattern, what):
        m = re.search(pattern, HELPER)
        if not m:
            raise SystemExit("canyon.lua: cannot find %s" % what)
        return m
    ident = one(r"local f = \{240, (\d+), (\d+), (\d+), VER,", "the identity it sends with")
    if [int(x) for x in ident.groups()] != W.ID:
        raise SystemExit("canyon.lua sends with identity %s, cywire.py says %s" % (ident.groups(), W.ID))
    rx = one(r"b\[2\] ~= (\d+) or b\[3\] ~= (\d+) or b\[4\] ~= (\d+) or b\[5\] ~= VER", "the identity it listens for")
    if [int(x) for x in rx.groups()] != W.ID:
        raise SystemExit("canyon.lua listens for identity %s, cywire.py says %s" % (rx.groups(), W.ID))
    if int(one(r"local VER = (\d+)", "VER").group(1)) != W.VERSION:
        raise SystemExit("canyon.lua: VER is not %d" % W.VERSION)
    ops = one(r"local HELLO, OBSERVE, READY, INPUT, BEAT = (\d+), (\d+), (\d+), (\d+), (\d+)", "its ops")
    if [int(x) for x in ops.groups()] != [W.OPS[k] for k in ("HELLO", "OBSERVE", "READY", "INPUT", "BEAT")]:
        raise SystemExit("canyon.lua: module ops differ")
    ops = one(r"local WELCOME, REJECT, FEEDBACK, ACK, RESYNC = (\d+), (\d+), (\d+), (\d+), (\d+)", "the host's ops")
    if [int(x) for x in ops.groups()] != [W.OPS[k] for k in ("WELCOME", "REJECT", "FEEDBACK", "ACK", "RESYNC")]:
        raise SystemExit("canyon.lua: host ops differ")
    ops = one(r"local CLOCK, STEPS, GRID, LOOK = (\d+), (\d+), (\d+), (\d+)", "the ops of the lights that keep time")
    if [int(x) for x in ops.groups()] != [W.OPS[k] for k in ("CLOCK", "STEPS", "GRID", "LOOK")]:
        raise SystemExit("canyon.lua: the light ops differ")
    look = one(r"local LK = \{(\d+), (\d+), (\d+), (\d+), (\d+)\}", "its brightnesses")
    if [int(x) for x in look.groups()] != W.LOOK[:5]:
        raise SystemExit("canyon.lua: LK is not cywire.py's LOOK")
    amber = one(r"local RED, AMBER, GREEN = \{255, 0, 0\}, \{255, (\d+), 0\}, \{0, 255, 0\}", "its colours")
    if int(amber.group(1)) != 2 * W.LOOK[5]:
        raise SystemExit("canyon.lua: amber is not cywire.py's")
    tape = one(r"local TAPE_CH, TAPE_CC = (\d+), (\d+)", "the TAPE controllers")
    if [int(x) for x in tape.groups()] != [W.TAPE_CHANNEL, W.TAPE_CC]:
        raise SystemExit("canyon.lua: TAPE controllers differ")
    kinds = one(r'local KINDS = \{\[0\] = "(\w+)", "(\w+)", "(\w+)"\}', "KINDS")
    if list(kinds.groups()) != [W.KINDS["EF44"], W.KINDS["EN16"], W.KINDS["PBF4"]]:
        raise SystemExit("canyon.lua: KINDS differ")
    silent = int(one(r"local SILENT = (\d+)", "SILENT").group(1))
    if silent * TICK_MS != HOST_EXPIRY_MS:
        raise SystemExit("canyon.lua: SILENT ticks are not the host's expiry")
    body = HELPER[HELPER.index("local PAL = {"):HELPER.index("local FAULT, NOHOST")]
    states = sorted(int(x) for x in re.findall(r"\[(\d+)\] = \{", body))
    if states != sorted(W.STATES.values()):
        raise SystemExit("canyon.lua's palette has states %s, cywire.py has %s" % (states, sorted(W.STATES.values())))
    if len(LOADED.encode("utf-8")) > 15000:
        raise SystemExit("canyon.lua, as loaded, is over 15 KB (%d)" % len(LOADED.encode("utf-8")))


# ------------------------------------------------------------------------------------- profiles
def element_events(kind):
    """The events of one element, every one listed (empty ones too), as SF-000's profiles list them."""
    if kind == "e":
        return [
            (0, "--[[@cb]] self:encoder_mode(2) self:encoder_velocity(0) self:encoder_sensitivity(100) self:button_mode(0) self:button_min(0) self:button_max(127)"),
            (2, "--[[@cb]] CY.turn(self)"),
            (3, "--[[@cb]] CY.press(self)"),
            (6, "--[[@cb]] CY.flush(self)"),
        ]
    if kind in "fp":
        return [
            (0, "--[[@cb]] self:potmeter_resolution(7) self:potmeter_min(0) self:potmeter_max(127)"),
            (1, "--[[@cb]] CY.move(self)"),
            (6, "--[[@cb]] CY.flush(self)"),
        ]
    return [
        (0, "--[[@cb]] self:button_mode(0) self:button_min(0) self:button_max(127)"),
        (3, "--[[@cb]] CY.press(self)"),
        (6, "--[[@cb]]"),
    ]


def system_events(setup):
    return [
        (0, setup),
        (4, "--[[@cb]] page_load(page_next())"),
        (6, "--[[@cb]] CY.tick(self)"),
    ]


def setup_code(role, inst):
    return ("--[[@cb]] INST=%d --[[@cb]] local p=string.format('/%%02X/canyon',page_current()) "
            "package.loaded[p]=nil CY=require(p) CY.init(self,%d,%d,INST,%d,%d)"
            % (inst, role["index"], W.MODULES[role["module"]], PROFILE_REVISION, role_hash(role)))


def profile(role, inst):
    kinds = W.KINDS[role["module"]]
    configs = [{"controlElementNumber": 255,
                "events": [{"event": ev, "config": c} for ev, c in system_events(setup_code(role, inst))]}]
    for e, k in enumerate(kinds):
        configs.append({"controlElementNumber": e,
                        "events": [{"event": ev, "config": c} for ev, c in element_events(k)]})
    name = "Canyon " + role["name"]
    for c in configs:
        for ev in c["events"]:
            n = len(ev["config"].encode("utf-8"))
            if n > MAX_EVENT:
                raise SystemExit("%s element %d event %d: %d bytes, over %d" % (name, c["controlElementNumber"], ev["event"], n, MAX_EVENT))
    desc = ("Canyon, for the %s (%s). Load it on Canyon's page only. Grid protocol %d, profile revision %d, instance %d."
            % (role["name"], role["what"], PROTOCOL, PROFILE_REVISION, inst))
    return {
        "id": str(uuid.uuid5(NS, "%s|%d" % (role["key"], inst))), "name": name, "description": desc,
        "type": role["module"], "configType": "profile", "version": EDITOR, "configs": configs,
        "files": [{"name": "canyon.lua", "content": LOADED}],
        "createdAt": STAMP, "modifiedAt": STAMP, "virtualPath": "",
    }


def instances(write):
    path = os.path.join(HERE, "instances.json")
    have = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8") as fh:
            have = json.load(fh)
    made = False
    for r in ROLES:
        if r["key"] not in have:
            have[r["key"]] = secrets.randbits(35) or 1
            made = True
    if made and write:
        with open(path, "w", encoding="utf-8") as fh:
            json.dump(have, fh, indent=2)
            fh.write("\n")
    return {k: int(v) for k, v in have.items()}


# ---------------------------------------------------------------------------- the program's side
def cxx():
    o = []
    w = o.append
    w("// Generated by grid/make.py from grid/canyon.lua and grid/cywire.py. Do not edit.")
    w("#pragma once")
    w("#include <cstdint>")
    w("")
    w("namespace canyon::gridwire {")
    w("constexpr int kProtocol = %d, kProfileRevision = %d, kVersion = %d;" % (PROTOCOL, PROFILE_REVISION, W.VERSION))
    w("constexpr std::uint8_t kId[3] = {%s};" % ", ".join("0x%02X" % b for b in W.ID))
    w("constexpr std::uint8_t kSf000Id[3] = {%s};   // SF-000's: known only so Canyon can say which page the Grid is on" % ", ".join("0x%02X" % b for b in W.SF000_ID))
    w("constexpr int kMaxPayload = %d, kMaxFrame = %d, kSeqWindow = %d;" % (W.MAX_PAYLOAD, W.MAX_FRAME, W.SEQ_WINDOW))
    w("constexpr int kTickMs = %d, kHostExpiryMs = %d;" % (TICK_MS, HOST_EXPIRY_MS))
    w("constexpr int kAllRoles = %d;" % W.ALL_ROLES)
    w("enum Op : std::uint8_t { %s };" % ", ".join("op%s = %d" % (k.title(), v) for k, v in W.OPS.items()))
    w("enum Reject : std::uint8_t { %s };" % ", ".join("rj%s = %d" % (v.title().replace(" ", ""), k) for k, v in W.REJECTS.items()))
    w("enum Module : std::uint8_t { %s };" % ", ".join("mod%s = %d" % (k, v) for k, v in W.MODULES.items()))
    w("enum State : std::uint8_t { %s };" % ", ".join("st%s = %d" % (k.title().replace(" ", ""), v) for k, v in W.STATES.items()))
    w("")
    w("// The six modules, by role number: where each sits (row, column from the top left) and its helper's hash.")
    w("struct Role { const char* name; Module module; int row, col; std::uint32_t hash; };")
    w("constexpr int kRoles = %d;" % len(ROLES))
    w("constexpr Role kRoleTable[kRoles] = {")
    for r in ROLES:
        w("    {\"%s\", mod%s, %d, %d, 0x%07Xu}," % (r["name"], r["module"], r["place"][0], r["place"][1], role_hash(r)))
    w("};")
    w("")
    w("// Elements by module: e encoder (with press), f fader, p pot, b button.")
    w("constexpr const char* kKinds[3] = {\"%s\", \"%s\", \"%s\"};" % (W.KINDS["EF44"], W.KINDS["EN16"], W.KINDS["PBF4"]))
    w("constexpr int kTurnCc = %d, kPressCc = %d, kMoveCc = %d, kPotCc = %d;" % (W.TURN_CC, W.PRESS_CC, W.MOVE_CC, W.POT_CC))
    w("// The eight TAPE faders arrive as plain controllers, a message a step.")
    w("constexpr int kTapeChannel = %d, kTapeCc = %d, kHelloTapePlain = %d;" % (W.TAPE_CHANNEL, W.TAPE_CC, W.HELLO_TAPE_PLAIN))
    w("")
    w("// How bright the lights that keep time are (0..127): rest, the pass, strikes, half strikes, landing; amber's green.")
    w("constexpr int kLook[6] = {%s};" % ", ".join(map(str, W.LOOK)))
    w("")
    w("// Test frames, made by the reference codec (grid/cywire.py).")
    w("struct Vector { const char* what; int op, role, session, seq; std::uint8_t payload[24]; int length; std::uint8_t frame[40]; int frameLength; };")
    vecs = [
        ("hello", "HELLO", 3, 0, 1, W.hello_payload(123456789, PROFILE_REVISION, role_hash(ROLES[3]), 1, 2, 0, 0, -1)),
        ("hello, tapes plain", "HELLO", 0, 0, 7, W.hello_payload(34359738367, PROFILE_REVISION, role_hash(ROLES[0]), 0, 3, 0, -1, 1, True)),
        ("welcome", "WELCOME", 3, 2097151, 1, W.sevens(123456789, 5)),
        ("input turn back", "INPUT", 0, 1000, 16383, [0, 20, 127]),
        ("observe", "OBSERVE", 4, 5, 2, [2, 4, 0, 7, 127]),
        ("feedback", "FEEDBACK", 5, 77, 9, W.feedback_payload([(15, "ARMED", 0), (3, "LEVEL", 100)])),
        ("ack", "ACK", 1, 99, 8191, []),
        ("clock", "CLOCK", 3, 77, 10, W.clock_payload(True, 1, 12, 37, 8000, 1360)),
        ("clock, slow, struck anew", "CLOCK", 0, 77, 14, W.clock_payload(True, 0, 0, 700, 48000, 16320, True)),
        ("grid", "GRID", 5, 77, 11, W.grid_payload((0x1111, 0x4444), (0x0101, 0x8000))),
        ("steps", "STEPS", 0, 77, 12, W.steps_payload({0: (0x1111, 0x0001), 3: (0xFFFF, 0xFFFF)})),
        ("look", "LOOK", 4, 77, 13, list(W.LOOK)),
        ("resync", "RESYNC", 127, 0, 0, []),
    ]
    w("constexpr Vector kVectors[] = {")
    for what, op, role, ses, seq, p in vecs:
        f = W.encode(op, role, ses, seq, p)
        assert W.decode(f) == {"op": W.OPS[op], "role": role, "session": ses, "seq": seq, "payload": p}
        w("    {\"%s\", %d, %d, %d, %d, {%s}, %d, {%s}, %d}," % (what, W.OPS[op], role, ses, seq, ", ".join(map(str, p)) or "0", len(p), ", ".join(map(str, f)), len(f)))
    w("};")
    w("} // namespace canyon::gridwire")
    return "\n".join(o) + "\n"


def outputs(write):
    check_helper()
    inst = instances(write)
    out = {}
    for r in ROLES:
        out["profiles/Canyon %s.json" % r["name"]] = json.dumps(profile(r, inst[r["key"]]), indent=2) + "\n"
    out[os.path.join("..", "app", "GridWire.h")] = cxx()
    return out


def main():
    check = "--check" in sys.argv[1:]
    bad = []
    for rel, text in outputs(not check).items():
        path = os.path.normpath(os.path.join(HERE, rel))
        if check:
            have = None
            if os.path.exists(path):
                with open(path, encoding="utf-8") as fh:
                    have = fh.read()
            if have != text:
                bad.append(rel)
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as fh:
                fh.write(text)
    if bad:
        print("not as make.py would make them:", *bad, sep="\n  ")
        return 1
    print("checked" if check else "written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
