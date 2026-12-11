"""The six profiles as they will be loaded, against the host and engine as they will be built.

    ./build_tools.sh                     (builds build/canyon-gridbench)
    python3 -m unittest discover -s grid/tests -v          (needs: pip install lupa)

Every test starts a Grid from cold: six modules with Canyon's profiles on page 4 (number 3 as the
Grid counts), wired to Canyon's real Grid host and engine. See gridsim.py for what is modelled and
what is not. Nothing here has touched a real module.
"""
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
POTS = ["FEEL", "GEAR", "DRIFT", "TRAIL"]
SHORT = ["TOUCH", "HEAT", "SPACE", "MEMORY"]
BUTTONS = ["STRIKE", "CHOKE", "BACK", "KEEP"]
LEFT_EF44, MIDDLE_EF44, RIGHT_EF44, LEFT_EN16, PBF4, RIGHT_EN16 = range(6)
WARM, PALE, COOL, RED, BLUE = (255, 96, 16), (200, 200, 200), (0, 200, 150), (255, 0, 0), (0, 80, 255)
TINT = [WARM, PALE, COOL, WARM, PALE, COOL]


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
            self.assertEqual(p[12] & W.HELLO_TAPE_PLAIN, W.HELLO_TAPE_PLAIN if mod in (LEFT_EF44, RIGHT_EF44) else 0)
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
                self.assertEqual((d["r"], d["g"], d["b"]), TINT[mod], "module %d element %d is not its side's colour" % (mod, e))
                self.assertEqual(d["rate"], 0, "module %d element %d is not steady" % (mod, e))
        # STRIKE breathes until time has started
        d = self.led(PBF4, 8)
        self.assertEqual((d["r"], d["g"], d["b"]), PALE)
        self.assertGreater(d["rate"], 0)
        # a knob's light is as bright as its value
        ring = [k for k, v in TURN.items() if v == "BED RING"][0]
        self.assertLessEqual(abs(self.led(*ring)["phase"] / 2 - 4 - 40 * self.param("BED RING")), 0.51)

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
            # and its light followed (to the nearest of its forty steps)
            if name not in stepped:
                self.assertLessEqual(abs(self.led(mod, e)["phase"] / 2 - 4 - 40 * self.param(name)), 0.51, name)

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
            if name.endswith(" TAPE"):
                voice = VOICES.index(name.split()[0])
                self.assertEqual(self.rig.plain_out[n0:], [(t0, mod, W.TAPE_CHANNEL, 176, W.TAPE_CC + voice, v)], name)
                self.assertEqual(self.inputs_from(mod, t0), [], name)
            else:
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
        self.assertLessEqual(len(ins), len(steps) // 40 + 3)
        self.assertEqual(ins[-1], (mod, 60 + e - 4, steps[-1]))
        self.assertAlmostEqual(self.param("WEIGHT"), steps[-1] / 127.0, places=4)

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
        mod, e = [k for k, v in PUSH.items() if v == "SNAP PRESENCE press"][0]
        self.assertEqual(self.colour(mod, e), (36, 36, 36), "a muted voice's PRESENCE is not drained")
        self.assertEqual(self.colour(LEFT_EF44, 2), (36, 36, 36), "a muted voice's WHEN is not drained")
        # KEEP held: it waits, then says let go; let go, the place is kept
        self.rig.do(lambda: m.button(11, True))
        self.rig.run(200)
        self.assertEqual(self.led(PBF4, 11)["shape"], 3, "KEEP held is not a slow pulse")
        self.rig.run(600)
        self.assertEqual(self.led(PBF4, 11)["shape"], 2, "KEEP ready is not a fast blink")
        self.rig.do(lambda: m.button(11, False))
        self.rig.run(200)
        place = round(self.param("TRAIL") * 6)
        self.assertEqual(self.rig.get("placeused %d" % place), 1)
        self.assertEqual(self.led(PBF4, 11)["phase"], 60, "KEEP's light does not say a world is kept here")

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
            self.assertEqual((d["r"], d["g"], d["b"], d["shape"]), RED + (3,), "an armed strip is not a slow red pulse")
        t0 = self.rig.now
        n0 = len(self.rig.plain_out)
        for v in range(1, 128):
            self.rig.do(lambda: m.absolute(e, v))
            self.rig.run(12, slice_ms=4)
            if v == 60:
                self.assertEqual(self.rig.get("rolling"), 1)
                d = self.led(mod, e)
                self.assertEqual((d["r"], d["g"], d["b"], d["rate"], d["phase"]), RED + (0, 255), "a rolling strip is not steady red")
        # every step went out the moment it happened, as a plain controller, and nothing else did
        sent = self.rig.plain_out[n0:]
        self.assertEqual([(ch, cmd, cc, v) for _, _, ch, cmd, cc, v in sent], [(10, 176, 108, v) for v in range(1, 128)])
        self.assertEqual([t for t, *_ in sent], [t0 + 12 * i for i in range(127)])
        self.assertEqual(self.inputs_from(mod, t0), [])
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
        self.assertEqual(self.colour(mod, e), COOL)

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
        self.assertEqual(self.colour(MIDDLE_EF44, 5), PALE)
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
        self.assertEqual(self.colour(MIDDLE_EF44, 4), PALE)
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
            self.assertEqual((d["r"], d["g"], d["b"]), tuple(c // 4 for c in TINT[mod]))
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
        self.assertLessEqual(from_host, 6 * 20 + 2 * 22)     # an answer to each, and STRIKE's light on and off each beat
        longest = max(len(d) for _, d in self.rig.host_out)
        self.assertLessEqual(longest, W.MAX_FRAME)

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
    def test_tape_faders_fall_back_to_frames(self):
        rig = gridsim.Rig(no_plain=True)
        self.addCleanup(rig.close)
        rig.begin()
        rig.power()
        rig.run(700)
        self.assertEqual(rig.get("in"), 6)
        self.assertTrue([s for s in rig.said() if "cannot send plain MIDI" in s])
        m = rig.mods[LEFT_EF44]
        rig.do(lambda: m.absolute(4, 90))
        rig.run(100)
        self.assertAlmostEqual(rig.get("param GROUND TAPE"), 90 / 127.0, places=4)
        self.assertEqual(rig.plain_out, [])
        self.assertTrue([s for s in rig.said() if "arriving in 40 ms frames" in s])


if __name__ == "__main__":
    unittest.main()
