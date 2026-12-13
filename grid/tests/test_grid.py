"""The six profiles as they will be loaded, against the host and engine as they will be built.

    ./build_tools.sh                     (builds build/canyon-gridbench)
    python3 -m unittest discover -s grid/tests -v          (needs: pip install lupa)

Every test starts a Grid from cold: six modules with Canyon's profiles on page 4 (number 3 as the
Grid counts), wired to Canyon's real Grid host and engine. See gridsim.py for what is modelled and
what is not. Nothing here has touched a real module.
"""
import math
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import cywire as W          # noqa: E402
import gridsim              # noqa: E402
import make                 # noqa: E402

VOICES = ["GROUND", "KNOCK", "SNAP", "DUST", "DEEP", "BED", "LINE", "HAZE"]
ROWS = ["TIME", "RETURN", "RING", "PRESENCE"]
KNOBS = ["PULSE", "ROOT", "SHADE", "CYCLE"]
LONG = ["ENERGY", "WEIGHT", "LIGHT", "TENSION"]
POTS = ["FEEL", "GEAR", "DRIFT", "SCALE"]
SHORT = ["TOUCH", "HEAT", "SPACE", "MEMORY"]
BUTTONS = ["STRIKE", "CHOKE", "FALL", "RISE"]
LEFT_EF44, MIDDLE_EF44, RIGHT_EF44, LEFT_EN16, PBF4, RIGHT_EN16 = range(6)
# red: how things stand; amber: chosen, or will strike; green: a strike landing; blue: waiting on the hand
RED, AMBER, GREEN, BLUE, MUTED, NO_HOST = (255, 0, 0), (255, 2 * W.LOOK[5], 0), (0, 255, 0), (0, 80, 255), (0, 20, 64), (40, 0, 0)
REST, PASS, STRIKES, HALF, LANDING = (2 * v for v in W.LOOK[:5])      # an LED's value is twice a brightness


def expected_surface():
    """What sits where, written out again from the design (not from the program): (module, element) -> names."""
    turn, push, absolute, button = {}, {}, {}, {}
    for side, mod in ((0, LEFT_EF44), (1, RIGHT_EF44)):
        for i in range(4):
            v = VOICES[side * 4 + i]
            turn[(mod, i)] = v + " WHEN"
            push[(mod, i)] = v + " WHEN press"
            absolute[(mod, 4 + i)] = v + " TAPE"
    for i in range(4):
        turn[(MIDDLE_EF44, i)] = KNOBS[i]
        push[(MIDDLE_EF44, i)] = KNOBS[i] + " press"
        absolute[(MIDDLE_EF44, 4 + i)] = LONG[i]
        absolute[(PBF4, i)] = POTS[i]
        absolute[(PBF4, 4 + i)] = SHORT[i]
        button[(PBF4, 8 + i)] = BUTTONS[i]
    for side, mod in ((0, LEFT_EN16), (1, RIGHT_EN16)):
        for r in range(4):
            for i in range(4):
                name = "%s %s" % (VOICES[side * 4 + i], ROWS[r])
                turn[(mod, r * 4 + i)] = name
                push[(mod, r * 4 + i)] = name + " press"
    return turn, push, absolute, button


TURN, PUSH, ABS, BUTTON = expected_surface()


class Grid(unittest.TestCase):
    firmware = True
    no_plain = False

    def setUp(self):
        self.rig = gridsim.Rig(firmware=self.firmware, no_plain=self.no_plain)
        self.addCleanup(self.rig.close)

    # ---- helpers
    def stand(self, places=None):
        """Leave every fader and pot somewhere of its own before the Grid is switched on."""
        self.places = {}
        for (mod, e), name in ABS.items():
            v = (11 + 29 * mod + 13 * e) % 128 if places is None else places.get(name, 0)
            self.places[name] = v
            m = self.rig.mods[mod]
            m.plog[e] = v
            m.phys[e] = v / 127.0

    def up(self, begin=True):
        self.stand()
        self.rig.bench.cmd("run 50")
        if begin:
            self.rig.begin()
        self.rig.power()
        self.rig.run(700)

    def param(self, name):
        return self.rig.get("param " + name)

    def led(self, mod, e):
        return self.rig.mods[mod].led(e)

    def colour(self, mod, e):
        d = self.led(mod, e)
        return (d["r"], d["g"], d["b"])

    def start(self):
        m = self.rig.mods[PBF4]
        self.rig.do(lambda: m.button(8, True))
        self.rig.do(lambda: m.button(8, False))

    def time(self):
        """Where time is, as the bench has it: sixteenths past the one at a moment (s), a sixteenth (s), the cycle, FEEL, started."""
        v = [x for x in self.rig.bench.cmd("get time") if x.startswith("val ")][0].split()[1:]
        return float(v[0]), float(v[1]), float(v[2]), int(v[3]), float(v[4]), int(v[5])

    def heard(self, ms):
        """The sixteenth heard nearest a moment of the rig's clock: (when, in the rig's ms; which of its bar)."""
        pos, at, per, cyc, feel, _ = self.time()
        off = self.rig.get("now") * 1000.0 - self.rig.now        # the bench's clock runs ahead of the rig's by this
        t = (ms + off) / 1000.0
        swing = min(1.0, max(0.0, feel / 0.6)) * 0.34 * per
        j0 = math.floor(pos + (t - at) / per)
        best = None
        for j in range(j0 - 1, j0 + 3):
            when = at + (j - pos) * per + (swing if j % 2 else 0.0)
            if best is None or abs(when - t) < abs(best[0] - t):
                best = (when, j % 16)
        return best[0] * 1000.0 - off, best[1]

    def passes(self, mod, since=0):
        """Each time the pass came to a light of an EN16: (ms, which light). The pass is a brighter red, or green on a strike."""
        out = []
        for t, role, e, rgb, value, rate in self.rig.led_log:
            if role == mod and t >= since and rate == 0 and ((rgb == RED and value == PASS) or rgb == GREEN):
                if not out or out[-1] != (t, e):
                    out.append((t, e))
        return out

    def mid_step(self):
        """Let time run to the middle of a sixteenth, so that counting begins and ends between strikes."""
        for _ in range(200):
            pos = self.time()[0]
            if 0.35 < pos - math.floor(pos) < 0.65:
                return
            self.rig.run(5)
        self.fail("time is not moving")

    def frames_from(self, mod, since=0):
        out = []
        for t, role, data in self.rig.sysex_out:
            if role == mod and t >= since:
                f = W.decode(data)
                self.assertIsNotNone(f, "module %d sent something that is not a sound Canyon frame: %s" % (mod, data))
                out.append(f)
        return out

    def inputs_from(self, mod, since=0):
        return [tuple(f["payload"]) for f in self.frames_from(mod, since) if f["op"] == W.OPS["INPUT"]]

    # ---- the tests
    def test_the_program_and_the_design_agree_on_what_sits_where(self):
        out = self.rig.bench.cmd("get surface")
        got = {"t": {}, "p": {}, "a": {}, "b": {}}
        for s in out:
            if s.startswith("ctl "):
                _, mod, e, kind, name = s.split(" ", 4)
                got[kind][(int(mod), int(e))] = name
        self.assertEqual(got["t"], TURN)
        self.assertEqual(got["p"], PUSH)
        self.assertEqual(got["a"], ABS)
        self.assertEqual(got["b"], BUTTON)
        self.assertEqual(sum(len(v) for v in got.values()), 112)

    def test_six_modules_come_in_and_everything_is_where_it_stands(self):
        self.up()
        self.assertEqual(self.rig.get("in"), 6)
        said = self.rig.said()
        self.assertEqual(len([s for s in said if "all six modules are in on Canyon's own profiles (page 4)" in s]), 1, said)
        self.assertFalse([s for s in said if "check:" in s or "cannot send plain" in s or "not the one this Canyon was built with" in s], said)
        inst = make.instances(False)
        for mod, m in self.rig.mods.items():
            st = m.state()
            self.assertTrue(st.admitted and st.ready and st.ses != 0, "module %d was not welcomed" % mod)
            hello = [f for f in self.frames_from(mod) if f["op"] == W.OPS["HELLO"]]
            self.assertTrue(hello)
            p = hello[0]["payload"]
            role = make.ROLES[mod]
            self.assertEqual(W.unsevens(p[0:5]), inst[role["key"]])
            self.assertEqual(p[5], make.PROFILE_REVISION)
            self.assertEqual(W.unsevens(p[6:10]), make.role_hash(role))
            self.assertEqual(p[10], W.MODULES[role["module"]])
            self.assertEqual(p[11], 3)
            self.assertEqual(p[12] & W.HELLO_TAPE_PLAIN, 0)        # (revision 4: no module sends plain controllers)
            self.assertEqual((p[13] - 64, p[14] - 64), (role["place"][1], -role["place"][0]))
        for name, v in self.places.items():
            self.assertAlmostEqual(self.param(name), v / 127.0, places=4, msg=name)
        # no INPUT was needed for any of that
        for mod in self.rig.mods:
            self.assertEqual(self.inputs_from(mod), [])
        self.assertEqual(self.rig.plain_out, [])
        self.assertEqual(self.rig.get("dropped"), 0)

    def test_the_lights_at_rest(self):
        self.up()
        for mod, m in self.rig.mods.items():
            for e in range(m.n):
                if (mod, e) == (PBF4, 8):
                    continue
                d = self.led(mod, e)
                self.assertIn((d["r"], d["g"], d["b"]), (RED, AMBER), "module %d element %d is neither red nor amber" % (mod, e))
                self.assertEqual(d["rate"], 0, "module %d element %d is not steady" % (mod, e))
        # STRIKE breathes until time has started
        d = self.led(PBF4, 8)
        self.assertEqual((d["r"], d["g"], d["b"]), RED)
        self.assertGreater(d["rate"], 0)
        # a pot's light is as bright as its value
        gear = [k for k, v in ABS.items() if v == "GEAR"][0]
        self.assertLessEqual(abs(self.led(*gear)["phase"] / 2 - 4 - 40 * self.param("GEAR")), 0.51)
        # the voice each EN16 is showing has the amber WHEN; the others are red
        self.assertEqual((self.rig.get("selected 0"), self.rig.get("selected 1")), (0, 4))
        self.assertEqual([self.colour(LEFT_EF44, e) for e in range(4)], [AMBER, RED, RED, RED])
        self.assertEqual([self.colour(RIGHT_EF44, e) for e in range(4)], [AMBER, RED, RED, RED])
        # each EN16 is its voice's bar: amber where it will strike (faint where it half strikes), dim red where it rests
        for mod, voice in ((LEFT_EN16, 0), (RIGHT_EN16, 4)):
            strike, half = [int(x) for x in [l for l in self.rig.bench.cmd("get bar %d 0" % voice) if l.startswith("val ")][0].split()[1:]]
            for i in range(16):
                d = self.led(mod, i)
                want = (AMBER, STRIKES) if strike >> i & 1 else (AMBER, HALF) if half >> i & 1 else (RED, REST)
                self.assertEqual(((d["r"], d["g"], d["b"]), d["phase"]), want, "module %d light %d" % (mod, i))
        self.assertEqual(self.passes(LEFT_EN16), [], "the pass ran before time had started")

    def test_every_knob_turns_its_own_parameter(self):
        self.up()
        stepped = set(KNOBS) | {v + " WHEN" for v in VOICES}
        for (mod, e), name in sorted(TURN.items()):
            m = self.rig.mods[mod]
            t0 = self.rig.now
            if name in stepped:
                before = self.rig.get("step " + name)
                d = 1 if before < 3 else -1
                self.rig.do(lambda: m.encoder(e, d))
                self.rig.run(100)
                self.assertEqual(self.rig.get("step " + name), before + d, name)
            else:
                before = self.param(name)
                d = 1 if before < 0.5 else -1
                self.rig.do(lambda: m.encoder(e, d))
                self.rig.run(100)
                self.assertAlmostEqual(self.param(name), before + d / 80.0, places=4, msg=name)
            self.assertEqual(self.inputs_from(mod, t0), [(mod, 20 + e, d & 127)], name)
            # and the voice it belongs to is the one in hand: its side's EN16 shows that voice's bar, its WHEN is amber
            voice = VOICES.index(name.split()[0]) if name.split()[0] in VOICES else None
            if voice is not None:
                self.assertEqual(self.rig.get("selected %d" % (voice // 4)), voice, name)
                self.assertEqual(self.colour(LEFT_EF44 if voice < 4 else RIGHT_EF44, voice % 4), AMBER, name)

    def test_a_hurried_hand_goes_further_and_a_ladder_never_skips(self):
        self.up()
        mod, e = [k for k, v in TURN.items() if v == "HAZE RETURN"][0]
        m = self.rig.mods[mod]
        before = self.param("HAZE RETURN")
        d = 1 if before < 0.5 else -1
        t0 = self.rig.now
        self.rig.do(lambda: m.encoder(e, 6 * d))        # six detents inside one 40 ms GAP
        self.rig.run(120)
        # the first at once, the other five summed at the GAP's end: one unhurried and five at three times
        self.assertEqual(self.inputs_from(mod, t0), [(mod, 20 + e, d & 127), (mod, 20 + e, (5 * d) & 127)])
        self.assertAlmostEqual(self.param("HAZE RETURN"), before + d * (1 + 15) / 80.0, places=4)
        mod, e = [k for k, v in TURN.items() if v == "BED WHEN"][0]
        m = self.rig.mods[mod]
        self.rig.do(lambda: m.encoder(e, -12))          # to the bottom of the ladder, however far that is
        self.rig.run(120)
        self.assertEqual(self.rig.get("step BED WHEN"), 0)
        self.assertEqual(self.colour(mod, e), (0, 0, 0), "a voice with no place in the bar is not dark")
        self.rig.do(lambda: m.encoder(e, 5))
        self.rig.run(120)
        self.assertEqual(self.rig.get("step BED WHEN"), 5)
        mod, e = [k for k, v in TURN.items() if v == "PULSE"][0]
        m = self.rig.mods[mod]
        before = self.rig.get("step PULSE")
        self.rig.do(lambda: m.encoder(e, 9))
        self.rig.run(120)
        self.assertEqual(self.rig.get("step PULSE"), before + 9)

    def test_every_fader_and_pot_moves_its_own_parameter(self):
        self.up()
        for (mod, e), name in sorted(ABS.items()):
            m = self.rig.mods[mod]
            t0 = self.rig.now
            n0 = len(self.rig.plain_out)
            v = (self.places[name] + 40) % 128
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(100)
            self.assertAlmostEqual(self.param(name), v / 127.0, places=4, msg=name)
            # (revision 4: the TAPE faders too, as numbered frames)
            self.assertEqual(self.rig.plain_out[n0:], [], name)
            cc = 20 + e if m.kinds[e] == "p" else 60 + e - 4
            self.assertEqual(self.inputs_from(mod, t0), [(mod, cc, v)], name)

    def test_a_swept_fader_is_paced_and_ends_where_it_stopped(self):
        self.up()
        mod, e = [k for k, v in ABS.items() if v == "WEIGHT"][0]
        m = self.rig.mods[mod]
        t0 = self.rig.now
        a = self.places["WEIGHT"]
        steps = list(range(a + 1, 128)) if a < 64 else list(range(a - 1, -1, -1))
        for v in steps:                                  # one step a millisecond: far faster than a frame a step would bear
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(1, slice_ms=1)
        self.rig.run(200)
        ins = self.inputs_from(mod, t0)
        self.assertLessEqual(len(ins), len(steps) // 20 + 3)      # (one frame a GAP of 20 ms, and the last)
        self.assertEqual(ins[-1], (mod, 60 + e - 4, steps[-1]))
        self.assertAlmostEqual(self.param("WEIGHT"), steps[-1] / 127.0, places=4)

    def test_no_fader_or_pot_value_is_ever_written(self):
        # (revision 5) the hardware reads a move against the value register: a light's level written there was sent
        # as the fader's place when a light changed mid-move (TAPE faders jumping to the bottom and back), and hid
        # the hand's arrival at that level (a fader that stopped short of the end)
        self.up()
        for mod, m in self.rig.mods.items():
            for e, k in enumerate(m.kinds):
                if k in "fp":
                    for v in (10, 100, 3, 0, 127, 64):
                        self.rig.do(lambda: m.absolute(e, v))
                        self.rig.run(30)
        self.rig.run(500)
        for mod, m in self.rig.mods.items():
            for e, k in enumerate(m.kinds):
                if k in "fp":
                    self.assertFalse(m.el(e).written, "module %d element %d had its value written" % (mod, e))

    def test_a_tape_slam_is_paced_at_tape_gap_and_ends_where_it_stopped(self):
        self.up()
        mod, e = [k for k, v in ABS.items() if v == "GROUND TAPE"][0]
        m = self.rig.mods[mod]
        t0 = self.rig.now
        a = self.places["GROUND TAPE"]
        steps = list(range(a + 1, 128)) if a < 64 else list(range(a - 1, -1, -1))
        for v in steps:                                  # one step a millisecond: a slam
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(1, slice_ms=1)
        self.rig.run(100)
        ins = self.inputs_from(mod, t0)
        self.assertLessEqual(len(ins), len(steps) // 6 + 3)       # (one frame a TAPE_GAP of 6 ms, and the last)
        self.assertGreaterEqual(len(ins), len(steps) // 8)
        self.assertEqual(ins[-1], (mod, 60 + e - 4, steps[-1]))
        self.assertAlmostEqual(self.param("GROUND TAPE"), steps[-1] / 127.0, places=4)

    def test_presses(self):
        self.up()
        m = self.rig.mods[PBF4]
        self.assertEqual(self.rig.get("started"), 0)
        self.rig.do(lambda: m.button(8, True))
        self.rig.do(lambda: m.button(8, False))
        self.rig.run(200)
        self.assertEqual(self.rig.get("started"), 1)
        self.assertEqual(self.inputs_from(PBF4)[-2:], [(PBF4, 40, 127), (PBF4, 40, 0)])
        self.rig.do(lambda: m.button(9, True))
        self.rig.run(150)
        self.assertEqual(self.rig.get("choke"), 1)
        self.assertEqual(self.led(PBF4, 9)["phase"], 255)
        self.assertGreater(self.led(PBF4, 8)["rate"], 0, "STRIKE does not wait again while choked")
        self.rig.do(lambda: m.button(9, False))
        self.rig.run(150)
        self.assertEqual(self.rig.get("choke"), 0)
        # every knob's press arrives as that knob's press
        for (mod, e), name in sorted(PUSH.items()):
            mm = self.rig.mods[mod]
            t0 = self.rig.now
            self.rig.do(lambda: mm.button(e, True))
            self.rig.run(30)
            self.rig.do(lambda: mm.button(e, False))
            self.rig.run(30)
            self.assertEqual(self.inputs_from(mod, t0), [(mod, 40 + e, 127), (mod, 40 + e, 0)], name)
        # PRESENCE pressed once each: every voice was muted by its own knob
        for v in range(8):
            self.assertEqual(self.rig.get("muted %d" % v), 1, VOICES[v])
        self.assertEqual(self.colour(LEFT_EF44, 2), MUTED, "a muted voice's WHEN is not blue")
        # (HAZE's PRESENCE was pressed last, so the right EN16 shows HAZE's bar: muted, it strikes nowhere)
        self.assertEqual(self.rig.get("selected 1"), 7)
        for i in range(16):
            d = self.led(RIGHT_EN16, i)
            if (d["r"], d["g"], d["b"]) != GREEN and d["phase"] != PASS:
                self.assertEqual(((d["r"], d["g"], d["b"]), d["phase"]), (RED, REST), "a muted voice's bar shows a strike at %d" % i)
        # RISE and FALL walk the chord up and down the scale the SCALE pot has picked; amber is the shorter way home
        p = self.rig.mods[PBF4]
        self.rig.do(lambda: p.absolute(3, 64))               # the pot at noon: Dorian
        self.rig.run(200)
        self.assertEqual((self.rig.get("scale"), self.rig.get("degree")), (3, 0))
        self.assertEqual((self.colour(PBF4, 10), self.colour(PBF4, 11)), (RED, RED), "at home neither FALL nor RISE should be amber")
        t0 = self.rig.now
        self.rig.do(lambda: m.button(11, True))
        self.rig.run(60)
        self.rig.do(lambda: m.button(11, False))
        self.rig.run(200)
        self.assertEqual(self.inputs_from(PBF4, t0), [(PBF4, 43, 127), (PBF4, 43, 0)])
        self.assertEqual(self.rig.get("degree"), 1, "RISE did not walk the chord up one")
        self.assertEqual((self.colour(PBF4, 10), self.colour(PBF4, 11)), (AMBER, RED), "one above home, FALL is the way home and should be amber")
        self.rig.do(lambda: m.button(10, True))
        self.rig.do(lambda: m.button(10, False))
        self.rig.do(lambda: m.button(10, True))
        self.rig.do(lambda: m.button(10, False))
        self.rig.run(200)
        self.assertEqual(self.rig.get("degree"), 6, "FALL twice from one above home is not the chord below home")
        self.assertEqual((self.colour(PBF4, 10), self.colour(PBF4, 11)), (RED, AMBER), "one below home, RISE is the way home and should be amber")
        self.rig.do(lambda: m.button(10, True))              # both down: home
        self.rig.do(lambda: m.button(11, True))
        self.rig.run(100)
        self.rig.do(lambda: m.button(10, False))
        self.rig.do(lambda: m.button(11, False))
        self.rig.run(200)
        self.assertEqual(self.rig.get("degree"), 0, "FALL and RISE together are not home")
        self.rig.do(lambda: p.absolute(3, 0))                # the pot hard left: Hijaz
        self.rig.run(200)
        self.assertEqual(self.rig.get("scale"), 0)
        self.assertEqual(self.rig.get("placeused 3"), 0, "something was kept: the worlds are meant to be gone")

    def test_a_take_through_the_real_profile(self):
        self.up()
        mod, e = [k for k, v in ABS.items() if v == "LINE TAPE"][0]
        wm, we = [k for k, v in PUSH.items() if v == "LINE WHEN press"][0]
        m, w = self.rig.mods[mod], self.rig.mods[wm]
        down = self.places["LINE TAPE"]
        for v in range(down - 1, -1, -1):
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(4, slice_ms=4)
        self.rig.run(300)
        old = self.rig.get("tape 6")
        self.rig.do(lambda: w.button(we, True))
        self.rig.run(700)
        self.rig.do(lambda: w.button(we, False))
        self.rig.run(100)
        self.assertEqual(self.rig.get("armed"), 6)
        for at in ((wm, we), (mod, e)):
            d = self.led(*at)
            self.assertEqual((d["r"], d["g"], d["b"], d["shape"]), RED + (2,), "an armed strip does not blink red")
        t0 = self.rig.now
        n0 = len(self.rig.plain_out)
        for v in range(1, 128):
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(12, slice_ms=4)
            if v == 60:
                self.assertEqual(self.rig.get("rolling"), 1)
                d = self.led(mod, e)
                self.assertEqual((d["r"], d["g"], d["b"], d["rate"], d["phase"]), RED + (0, 255), "a rolling strip is not steady red")
        # (revision 4) every step went out as a numbered frame the moment it happened (they are 12 ms apart here,
        # more than TAPE_GAP), and no plain controller did
        self.assertEqual(self.rig.plain_out[n0:], [])
        self.assertEqual(self.inputs_from(mod, t0), [(mod, 60 + e - 4, v) for v in range(1, 128)])
        self.rig.run(900)
        self.assertEqual(self.rig.get("armed"), -1)
        self.assertNotEqual(self.rig.get("tape 6"), old, "nothing was printed")
        # the fader is at the top and the take starts at the bottom: its light says bring it down
        d = self.led(mod, e)
        self.assertEqual((d["r"], d["g"], d["b"], d["shape"]), BLUE + (1,))
        for v in range(126, -1, -2):
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(6, slice_ms=3)
        self.rig.run(300)
        self.assertIn(self.colour(mod, e), (RED, AMBER))     # the tape under the head again: amber if an attack is there

    def test_a_page_change_lets_go_and_coming_back_waits(self):
        self.up()
        m = self.rig.mods[PBF4]
        self.rig.do(lambda: m.button(8, True))
        self.rig.do(lambda: m.button(8, False))
        self.rig.do(lambda: m.button(9, True))               # CHOKE held as the page changes
        self.rig.run(100)
        self.assertEqual(self.rig.get("choke"), 1)
        t0 = self.rig.now
        self.rig.to_page(0)                                  # the side button: another instrument's page
        self.rig.run(50)
        # the old page let the press go on its way out
        self.assertEqual(self.inputs_from(PBF4, t0), [(PBF4, 41, 0)])
        self.assertEqual(self.rig.get("choke"), 0)
        energy_was, heat_was, deep_was = self.param("ENERGY"), self.param("HEAT"), self.param("DEEP TAPE")
        # over there the same faders are something else, and get moved
        self.rig.mods[MIDDLE_EF44].absolute(4, 5)
        self.rig.mods[PBF4].absolute(5, 120)
        self.rig.mods[RIGHT_EF44].absolute(4, 100)
        self.rig.run(4600)
        self.assertEqual(self.rig.get("in"), 0)
        said = self.rig.said()
        self.assertTrue([s for s in said if "the Grid has gone quiet" in s], said)
        self.rig.to_page(3)
        self.rig.run(700)
        self.assertEqual(self.rig.get("in"), 6)
        said = self.rig.said()
        self.assertTrue([s for s in said if "the Grid is back: all six modules are in (page 4)" in s], said)
        self.assertTrue([s for s in said if "3 faders and pots stand somewhere else" in s], said)
        self.assertEqual((self.param("ENERGY"), self.param("HEAT"), self.param("DEEP TAPE")), (energy_was, heat_was, deep_was))
        for at, up in (((MIDDLE_EF44, 4), True), ((PBF4, 5), False), ((RIGHT_EF44, 4), self.places["DEEP TAPE"] > 100)):
            d = self.led(*at)
            self.assertEqual((d["r"], d["g"], d["b"]), BLUE, at)
            self.assertEqual(d["shape"], 0 if up else 1, at)
        # one that did not move is simply live
        self.assertEqual(self.colour(MIDDLE_EF44, 5), RED)
        # brought part of the way: nothing; through where it was: caught, and it follows
        mm = self.rig.mods[MIDDLE_EF44]
        self.rig.do(lambda: mm.absolute(4, 6))
        self.rig.run(100)
        self.assertEqual(self.param("ENERGY"), energy_was)
        for v in range(7, 128, 3):
            self.rig.do(lambda: mm.absolute(4, v))
            self.rig.run(45)
        self.rig.run(100)
        self.assertAlmostEqual(self.param("ENERGY"), 127 / 127.0, places=4)
        self.assertEqual(self.colour(MIDDLE_EF44, 4), RED)
        rm = self.rig.mods[RIGHT_EF44]
        target = round(deep_was * 127)
        self.rig.do(lambda: rm.absolute(4, target))          # a TAPE fader put back exactly
        self.rig.run(100)
        self.assertEqual(self.rig.get("caught 2 4"), 1)

    def test_canyon_stops_and_starts_again_under_the_modules(self):
        self.up()
        self.rig.end()                                       # Canyon quits
        for mod, m in self.rig.mods.items():
            st = m.state()
            self.assertFalse(st.admitted)
            d = self.led(mod, 0)
            self.assertEqual((d["r"], d["g"], d["b"]), NO_HOST)
            self.assertGreater(d["rate"], 0)
        hellos = len([1 for _, _, d in self.rig.sysex_out if W.decode(d)["op"] == W.OPS["HELLO"]])
        self.rig.run(3000)                                   # nobody home: each asks once a second, and is not answered
        again = len([1 for _, _, d in self.rig.sysex_out if W.decode(d)["op"] == W.OPS["HELLO"]])
        self.assertEqual(self.rig.get("in"), 0)
        self.assertGreaterEqual(again - hellos, 12)
        self.rig.said()
        self.rig.begin()                                     # Canyon starts
        self.rig.run(700)
        self.assertEqual(self.rig.get("in"), 6)
        for name, v in self.places.items():                  # nothing moved, so nothing waits
            self.assertAlmostEqual(self.param(name), v / 127.0, places=4, msg=name)
        self.assertFalse([s for s in self.rig.said() if "somewhere else" in s])

    def test_modules_left_unanswered_say_so_and_come_back(self):
        self.up()
        # the cable to the computer is pulled: the modules run on, unheard and unanswered
        for _ in range(100):
            self.rig.now += 50
            for m in self.rig.mods.values():
                m.advance(self.rig.now)
            self.rig.queue = []
        for mod, m in self.rig.mods.items():
            self.assertFalse(m.state().admitted, "module %d still thinks Canyon is there after five seconds of silence" % mod)
            self.assertGreater(self.led(mod, 1)["rate"], 0)
        self.rig.bench.cmd("run 5000")                       # meanwhile, for Canyon, five seconds of nothing
        self.assertEqual(self.rig.get("in"), 0)
        self.rig.run(1200)                                   # plugged back in
        self.assertEqual(self.rig.get("in"), 6)

    def test_quiet_traffic(self):
        self.up()
        m = self.rig.mods[PBF4]
        self.rig.do(lambda: m.button(8, True))
        self.rig.do(lambda: m.button(8, False))
        self.rig.run(500)
        a, b = len(self.rig.sysex_out), len(self.rig.host_out)
        self.rig.run(10000)
        from_modules, from_host = len(self.rig.sysex_out) - a, len(self.rig.host_out) - b
        self.assertEqual(from_modules, 6 * 20)               # six heartbeats twice a second, and nothing else
        # an answer to each; where the bar is, once a beat to each of the five that keep time; their bars and how
        # bright again now and then; the phrase moving on the middle faders
        self.assertLessEqual(from_host, 6 * 20 + 5 * 21 + 5 * 3 + 6 + 4)
        longest = max(len(d) for _, d in self.rig.host_out)
        self.assertLessEqual(longest, W.MAX_FRAME)

    def test_the_pass_runs_with_what_is_heard(self):
        self.up()
        self.rig.bench.cmd("latency 28")                     # a sound card that takes 28 ms to turn samples into sound
        self.start()
        self.rig.run(300, slice_ms=1)
        t0 = self.rig.now
        self.rig.run(4000, slice_ms=1)                       # two bars, the modules' timers to the millisecond
        for mod in (LEFT_EN16, RIGHT_EN16):
            seen = self.passes(mod, t0)
            self.assertGreaterEqual(len(seen), 30)
            for (t, e), (t2, e2) in zip(seen, seen[1:]):
                self.assertEqual(e2, (e + 1) % 16, "the pass skipped or repeated a step on module %d at %d ms" % (mod, t2))
            for t, e in seen:
                when, which = self.heard(t)
                self.assertEqual(which, e, "module %d lit step %d as step %d was heard" % (mod, e, which))
                self.assertLessEqual(abs(t - when), 3.0, "module %d lit step %d %.1f ms from when it is heard" % (mod, e, t - when))
        # the first thing either EN16 showed was the one, and nothing before it
        first = self.passes(LEFT_EN16)[0]
        self.assertEqual(first[1], 0)
        self.assertLessEqual(abs(first[0] - self.heard(first[0])[0]), 3.0)
        # where GROUND lands the pass is green, elsewhere a brighter red
        landed = sorted({e for t, role, e, rgb, value, rate in self.rig.led_log if role == LEFT_EN16 and t >= t0 and rgb == GREEN})
        self.assertEqual(landed, [0, 4, 8, 12])
        # the heartbeats went on at their own pace through all of it
        beats = [t for t, role, d in self.rig.sysex_out if role == LEFT_EN16 and W.decode(d)["op"] == W.OPS["BEAT"] and t >= t0]
        self.assertTrue(7 <= len(beats) <= 9, beats)

    def test_a_strike_lights_its_when_green_and_strike_beats(self):
        self.up()
        self.start()
        self.rig.run(600)
        self.mid_step()
        t0 = self.rig.now
        before = [int(x) for x in [l for l in self.rig.bench.cmd("get strikes") if l.startswith("val ")][0].split()[1:]]
        self.rig.run(8000)
        self.mid_step()
        after = [int(x) for x in [l for l in self.rig.bench.cmd("get strikes") if l.startswith("val ")][0].split()[1:]]
        for voice in range(8):
            mod, e = (LEFT_EF44 if voice < 4 else RIGHT_EF44), voice % 4
            green = [t for t, role, el, rgb, value, rate in self.rig.led_log if role == mod and el == e and t >= t0 and rgb == GREEN]
            self.assertEqual(len(green), after[voice] - before[voice], "%s struck %d times and its WHEN went green %d times" % (VOICES[voice], after[voice] - before[voice], len(green)))
            if green:
                self.assertEqual(self.colour(mod, e) in (RED, AMBER, GREEN), True)
        self.assertGreater(after[0] - before[0], 12)         # (GROUND is on the beat: four bars of them)
        # STRIKE beats red, brightest on the one
        beats = [(t, value) for t, role, el, rgb, value, rate in self.rig.led_log if role == PBF4 and el == 8 and t >= t0 and rgb == RED and rate == 0 and value in (PASS, 254)]
        self.assertTrue(15 <= len(beats) <= 17, len(beats))
        self.assertEqual(len([1 for t, value in beats if value == 254]), 4)
        for t, value in beats:
            when, which = self.heard(t)
            self.assertEqual(which % 4, 0)
            self.assertLessEqual(abs(t - when), 25.0)        # (this rig's clock moves 5 ms at a time: timers up to that late)

    def test_the_pass_survives_late_timers_a_new_pace_and_swing(self):
        self.up()
        self.start()
        self.rig.run(500, slice_ms=7)                        # every timer up to 7 ms late, and each step timed from the last
        t0 = self.rig.now
        self.rig.run(6000, slice_ms=7)
        seen = self.passes(LEFT_EN16, t0)
        self.assertGreaterEqual(len(seen), 44)
        for (t, e), (t2, e2) in zip(seen, seen[1:]):
            self.assertEqual(e2, (e + 1) % 16, "late timers made the pass skip or repeat at %d ms" % t2)
        for t, e in seen:
            when, which = self.heard(t)
            self.assertEqual(which, e)
            self.assertLessEqual(when - t, 1.0, "a step was lit before it was heard")
            self.assertLessEqual(t - when, 30.0, "late timers put the pass %.0f ms behind" % (t - when))
        # faster, and with swing: the offbeat sixteenths are heard later and lit later
        m = self.rig.mods[MIDDLE_EF44]
        self.rig.do(lambda: m.encoder(0, 30))
        p = self.rig.mods[PBF4]
        self.rig.do(lambda: p.absolute(0, 76))
        self.rig.run(3000)
        self.rig.run(700, slice_ms=1)
        t1 = self.rig.now
        self.rig.run(3000, slice_ms=1)
        seen = self.passes(RIGHT_EN16, t1)
        gaps = []
        for (t, e), (t2, e2) in zip(seen, seen[1:]):
            self.assertEqual(e2, (e + 1) % 16)
            if e % 2 == 0:
                gaps.append(t2 - t)
        for t, e in seen:
            when, which = self.heard(t)
            self.assertEqual(which, e)
            self.assertLessEqual(abs(t - when), 3.0)
        per = self.time()[2] * 1000.0
        self.assertGreater(min(gaps), 1.25 * per, "swing did not reach the lights")

    def test_the_bar_shown_follows_the_hand_and_the_cycle(self):
        self.up()
        self.start()
        self.rig.run(400)
        # KNOCK strikes on beat three: with a hand on one of its knobs the left EN16 is its bar
        mod, e = [k for k, v in TURN.items() if v == "KNOCK RING"][0]
        m = self.rig.mods[mod]
        self.rig.do(lambda: m.encoder(e, 1))
        self.rig.run(300)
        self.assertEqual(self.rig.get("selected 0"), 1)
        self.assertEqual([self.colour(LEFT_EF44, i) in (AMBER, GREEN) for i in range(4)], [False, True, False, False])
        amber = [i for i in range(16) if self.colour(LEFT_EN16, i) in (AMBER, GREEN)]
        self.assertEqual(amber, [8])
        # GROUND once every two bars: the bar that has it shows it, the other is bare, and each is there on its one
        w = self.rig.mods[LEFT_EF44]
        step = self.rig.get("step GROUND WHEN")
        self.rig.do(lambda: w.encoder(0, 3 - step))          # the rung "2 bars"
        self.rig.run(300)
        self.assertEqual(self.rig.get("selected 0"), 0)
        t0 = self.rig.now
        self.rig.run(8200, slice_ms=5)                       # four bars and a little
        ones = [t for t, el in self.passes(LEFT_EN16, t0) if el == 0]
        green = [t for t, role, el, rgb, value, rate in self.rig.led_log if role == LEFT_EN16 and el == 0 and t >= t0 and rgb == GREEN]
        self.assertTrue(4 <= len(ones) <= 5 and len(green) in (2, 3), (ones, green))
        # (between two of GROUND's bars, in the bare one, no light of the EN16 is amber)
        bare = [t for t in ones if t not in green]
        for t in bare:
            ambers = [el for tt, role, el, rgb, value, rate in self.rig.led_log if role == LEFT_EN16 and t <= tt < t + 1900 and rgb == AMBER]
            self.assertEqual(ambers, [], "a bar with no strike in it showed one")

    def test_a_module_that_comes_again_and_canyon_stopping(self):
        self.up()
        self.start()
        self.rig.run(1000)
        self.rig.to_page(0)                                  # away: nothing of Canyon's runs there
        self.rig.run(1000)
        self.rig.to_page(3)                                  # and back while time runs
        self.rig.run(1500)
        self.rig.run(700, slice_ms=1)                        # (timers set while the rig's clock was coarse have run out)
        t0 = self.rig.now
        self.rig.run(2000, slice_ms=1)
        for mod in (LEFT_EN16, RIGHT_EN16):
            seen = self.passes(mod, t0)
            self.assertGreaterEqual(len(seen), 15, "module %d does not keep time after coming back" % mod)
            for t, e in seen:
                when, which = self.heard(t)
                self.assertEqual(which, e)
                self.assertLessEqual(abs(t - when), 3.0)
        self.rig.end()                                       # Canyon quits: nothing is left stepping
        n = len(self.rig.led_log)
        self.rig.run(1500)
        self.assertEqual([x for x in self.rig.led_log[n:] if x[5] == 0], [], "a light was still being stepped after Canyon stopped")
        for mod in self.rig.mods:
            self.assertEqual(self.colour(mod, 0), NO_HOST)

    def test_a_refused_module_shows_it(self):
        self.stand()
        twin = self.rig.mods[LEFT_EN16].profiles[3]
        self.right = self.rig.mods[RIGHT_EN16].profiles[3]
        self.rig.mods[RIGHT_EN16].profiles[3] = twin         # the left EN16's profile loaded on both EN16s
        self.rig.bench.cmd("run 50")
        self.rig.begin()
        self.rig.power()
        self.rig.run(6000)
        self.assertEqual(self.rig.get("in"), 4)
        said = self.rig.said()
        self.assertEqual(len([s for s in said if "left EN16: the same profile is on two modules" in s]), 1, said)
        for i in (LEFT_EN16, RIGHT_EN16):                    # neither is let in, and both show it
            self.assertFalse(self.rig.mods[i].state().admitted)
            d = self.led(i, 0)
            self.assertEqual((d["r"], d["g"], d["b"], d["shape"]), RED + (2,), "a refused module is not blinking red")
        self.rig.mods[RIGHT_EN16].profiles[3] = self.right   # the right EN16 is given its own, and stored
        self.rig.mods[RIGHT_EN16].activate(3)
        self.rig.drain()
        self.rig.run(4500)
        self.assertEqual(self.rig.get("in"), 6)

    def test_a_copy_loaded_while_canyon_runs_is_caught(self):
        self.up()
        self.assertEqual(self.rig.get("in"), 6)
        self.rig.said()
        self.rig.mods[RIGHT_EN16].profiles[3] = self.rig.mods[LEFT_EN16].profiles[3]
        self.rig.mods[RIGHT_EN16].activate(3)                # the wrong profile stored on the right EN16
        self.rig.drain()
        self.rig.run(8000)
        said = self.rig.said()
        self.assertEqual(len([s for s in said if "left EN16: the same profile is on two modules" in s]), 1, said)
        for i in (LEFT_EN16, RIGHT_EN16):
            self.assertFalse(self.rig.mods[i].state().admitted)
        self.assertEqual(self.rig.get("in"), 4)

    # ---- the wire between the modules and Canyon is not always clean (a busy Grid hands a frame over twice, or
    #      late): nobody is refused for it
    def busy_hands(self):
        """A few seconds of hands on everything: knobs turned, faders and pots moved, a press."""
        for k in range(60):
            self.rig.do(lambda: self.rig.mods[LEFT_EN16].encoder(k % 16, 1))
            self.rig.do(lambda: self.rig.mods[RIGHT_EN16].encoder((k * 5) % 16, -1))
            self.rig.do(lambda: self.rig.mods[MIDDLE_EF44].encoder(k % 4, 1))
            self.rig.do(lambda: self.rig.mods[LEFT_EF44].absolute(4 + k % 4, 20 + k))        # TAPE faders: plain controllers
            self.rig.do(lambda: self.rig.mods[MIDDLE_EF44].absolute(4 + k % 4, 30 + k))
            self.rig.do(lambda: self.rig.mods[PBF4].absolute(k % 8, 40 + k))
            self.rig.run(50)
        self.rig.do(lambda: self.rig.mods[PBF4].button(8, True))
        self.rig.do(lambda: self.rig.mods[PBF4].button(8, False))
        self.rig.run(3000)

    def all_in(self, what):
        said = self.rig.said()
        self.assertEqual([s for s in said if "same profile" in s or "gone quiet" in s or "back in" in s], [], what)
        self.assertEqual(self.rig.get("in"), 6, what)
        for i, m in self.rig.mods.items():
            self.assertTrue(m.state().admitted, "%s: module %d is out" % (what, i))
            self.assertEqual(m.state().rejected, 0, "%s: module %d was refused" % (what, i))

    def test_every_frame_heard_twice(self):
        self.up()
        self.rig.said()
        welcomed = len([d for _, d in self.rig.host_out if d[5] == W.OPS["WELCOME"]])
        self.rig.echo = True
        ring = self.rig.get("param KNOCK RING")
        self.rig.do(lambda: self.rig.mods[LEFT_EN16].encoder(9, 1))        # KNOCK RING, one detent
        self.rig.run(300)
        one = self.rig.get("param KNOCK RING") - ring
        self.assertGreater(one, 0.0)
        self.rig.echo = False
        self.rig.run(1000)
        self.rig.do(lambda: self.rig.mods[LEFT_EN16].encoder(9, 1))
        self.rig.run(300)
        self.assertAlmostEqual(self.rig.get("param KNOCK RING") - ring - one, one, places=5, msg="a detent heard twice was taken twice")
        self.rig.echo = True
        self.busy_hands()
        self.all_in("every frame heard twice")
        self.assertEqual(len([d for _, d in self.rig.host_out if d[5] == W.OPS["WELCOME"]]), welcomed, "a module was welcomed again")

    def test_frames_heard_out_of_order(self):
        self.up()
        self.rig.said()
        self.rig.late = True
        self.busy_hands()
        self.all_in("frames heard out of order")

    def test_a_cold_start_on_a_rough_wire(self):
        self.rig.echo = True
        self.rig.late = True
        self.stand()
        self.rig.begin()
        self.rig.power()
        self.rig.run(2500)
        self.assertEqual(self.rig.get("in"), 6)
        self.rig.said()
        self.busy_hands()
        self.all_in("a cold start with every frame twice and some late")


class GridSwapped(unittest.TestCase):
    def test_two_profiles_on_each_other_s_modules_are_pointed_out(self):
        rig = gridsim.Rig()
        self.addCleanup(rig.close)
        a, b = rig.mods[LEFT_EF44].profiles[3], rig.mods[RIGHT_EF44].profiles[3]
        rig.mods[LEFT_EF44].profiles[3], rig.mods[RIGHT_EF44].profiles[3] = b, a
        rig.begin()
        rig.power()
        rig.run(700)
        said = rig.said()
        self.assertEqual(rig.get("in"), 6)
        self.assertTrue([s for s in said if "check: the right EF44 profile is on the module that sits where the left EF44 belongs" in s], said)
        self.assertTrue([s for s in said if "check: the left EF44 profile is on the module that sits where the right EF44 belongs" in s], said)

    def test_the_cable_in_another_module_changes_nothing(self):
        rig = gridsim.Rig(origin=(1, -1))                    # the cable in the PBF4: every place is counted from there
        self.addCleanup(rig.close)
        rig.begin()
        rig.power()
        rig.run(700)
        self.assertEqual(rig.get("in"), 6)
        self.assertFalse([s for s in rig.said() if "check:" in s])
        m = rig.mods[LEFT_EN16]
        before = rig.get("param GROUND TIME")
        rig.do(lambda: m.encoder(0, 1))
        rig.run(100)
        self.assertAlmostEqual(rig.get("param GROUND TIME"), before + 1 / 80.0, places=4)


class GridHumanNames(Grid):
    """The same, in a runtime that knows the human names only (the helper's fallbacks)."""
    firmware = False


class GridWithoutPlainMidi(unittest.TestCase):
    def test_tape_faders_come_in_frames(self):
        rig = gridsim.Rig(no_plain=True)
        self.addCleanup(rig.close)
        rig.begin()
        rig.power()
        rig.run(700)
        self.assertEqual(rig.get("in"), 6)
        m = rig.mods[LEFT_EF44]
        rig.do(lambda: m.absolute(4, 90))
        rig.run(100)
        self.assertAlmostEqual(rig.get("param GROUND TAPE"), 90 / 127.0, places=4)
        self.assertEqual(rig.plain_out, [])
        self.assertFalse([s for s in rig.said() if "plain MIDI" in s or "40 ms frames" in s])



if __name__ == "__main__":
    unittest.main()
