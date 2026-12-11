"""Canyon's Grid wire, in Python: a second account of it, written from the description and not
from the Lua or the C++, so that the three can be held against each other.

  F0 7D 43 59 | version | op | role | session (3) | seq (2) | length | payload | check | F7

Every number after F0 is 7-bit. session and seq go least significant seven bits first. check is
the sum of version .. last payload byte, masked to seven bits. It is SF-000's Grid frame with
Canyon's own identity (43 59, "CY", where SF-000 has 53 47), so a module on one instrument's page
is not heard by the other.
"""

ID = [0x7D, 0x43, 0x59]
SF000_ID = [0x7D, 0x53, 0x47]
VERSION = 1
MAX_PAYLOAD = 100
MAX_FRAME = 115
SEQ_WINDOW = 8192
ALL_ROLES = 127

OPS = {"HELLO": 1, "OBSERVE": 2, "READY": 3, "INPUT": 4, "BEAT": 5,
       "WELCOME": 65, "REJECT": 66, "FEEDBACK": 67, "ACK": 68, "RESYNC": 69,
       # the lights that keep time (profile revision 2): the module steps its own lights from these
       "CLOCK": 70, "STEPS": 71, "GRID": 72, "LOOK": 73}
OP_NAMES = {v: k for k, v in OPS.items()}
REJECTS = {1: "ROLE TAKEN", 2: "PROFILE MISMATCH", 3: "PROTOCOL VERSION", 4: "UNKNOWN ROLE"}
MODULES = {"EF44": 0, "EN16": 1, "PBF4": 2}
KINDS = {"EF44": "eeeeffff", "EN16": "e" * 16, "PBF4": "ppppffffbbbb"}

# what a light can be told to be (the helper's palette has exactly these)
STATES = {"OFF": 0, "LEVEL": 1, "WAIT": 2, "FULL": 3, "PICKUP UP": 4, "PICKUP DOWN": 5, "MUTED": 6,
          "UNDO": 7, "ARMED": 8, "TAKING": 9, "READY": 10, "SELECTED": 11, "FAULT": 13, "NO HOST": 15}

# how bright, 0..127: a step at rest, the pass, a step that strikes, one that half strikes, a strike landing;
# then how much green there is in amber (0..127, doubled on the module)
LOOK = [5, 45, 70, 16, 110, 48]

# INPUT's second byte: which control, by kind
TURN_CC, PRESS_CC, MOVE_CC, POT_CC = 20, 40, 60, 20
# the eight TAPE faders, as plain controllers
TAPE_CHANNEL, TAPE_CC = 10, 102
HELLO_TAPE_PLAIN = 4      # a bit of HELLO's rotation byte: this module's TAPE faders speak plain controllers


def sevens(v, n):
    return [(v >> (7 * i)) & 127 for i in range(n)]


def unsevens(b):
    v = 0
    for i, x in enumerate(b):
        v |= x << (7 * i)
    return v


def encode(op, role, session, seq, payload):
    if isinstance(op, str):
        op = OPS[op]
    if not 0 <= len(payload) <= MAX_PAYLOAD:
        raise ValueError("payload length")
    body = [VERSION, op & 127, role & 127] + sevens(session, 3) + sevens(seq, 2) + [len(payload)] + [p & 127 for p in payload]
    return [0xF0] + ID + body + [sum(body) & 127, 0xF7]


def decode(frame):
    """-> dict(op, role, session, seq, payload), or None if it is not a whole, sound Canyon frame."""
    f = list(frame)
    if len(f) < 15 or len(f) > MAX_FRAME or f[0] != 0xF0 or f[-1] != 0xF7 or f[1:4] != ID:
        return None
    if any(b > 127 for b in f[1:-1]) or f[4] != VERSION:
        return None
    n = f[12]
    if len(f) != 15 + n or (sum(f[4:13 + n]) & 127) != f[13 + n]:
        return None
    return {"op": f[5], "role": f[6], "session": unsevens(f[7:10]), "seq": unsevens(f[10:12]), "payload": f[13:13 + n]}


def hello_payload(instance, revision, hash28, module, page, rotation, x, y, tape_plain=False):
    clamp = lambda v: max(0, min(127, v))
    return (sevens(instance, 5) + [revision] + sevens(hash28, 4) +
            [module, page, (rotation & 3) | (HELLO_TAPE_PLAIN if tape_plain else 0), clamp(x + 64), clamp(y + 64)])


def feedback_payload(items):
    """items: (element, state name or number, level)"""
    p = [len(items)]
    for e, st, lv in items:
        p += [e, STATES[st] if isinstance(st, str) else st, lv]
    return p


def clock_payload(run, parity, step, delay_ms, period64, swing64, show_before=False):
    """CLOCK: is time running; the parity of the bar the next sixteenth is in; whether the sixteenth before it is
    sounding now and must be shown at once (time has just begun, or been struck anew); which sixteenth of its bar
    the next one is; how long until it is heard (ms); how long a sixteenth is and how much later the offbeat
    ones come (64ths of a ms)."""
    top = (1 << 21) - 1
    return [(1 if run else 0) | ((parity & 1) << 1) | (4 if show_before else 0), step & 15] + \
        sevens(max(0, min(16383, delay_ms)), 2) + sevens(max(1, min(top, period64)), 3) + sevens(max(0, min(top, swing64)), 3)


def grid_payload(even, odd):
    """GRID (an EN16): the bar it shows, for bars of even number and of odd. even, odd: (strikes, half strikes),
    a bit to a sixteenth."""
    p = []
    for strikes, half in (even, odd):
        p += sevens(strikes & 0xFFFF, 3) + sevens(half & 0xFFFF, 3)
    return p


def steps_payload(masks):
    """STEPS: the sixteenths at which each listed light flashes. masks: {element: (bits in even bars, bits in odd bars)}."""
    p = [len(masks)]
    for e in sorted(masks):
        p += [e] + sevens(masks[e][0] & 0xFFFF, 3) + sevens(masks[e][1] & 0xFFFF, 3)
    return p
