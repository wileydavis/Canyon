# Canyon on the Grid: its own profiles

Six Grid Editor profiles, one for each module, that put Canyon's own small
program on a page of the Grid. With them loaded there is nothing to map and
nothing to remember about pages, cables or knob positions:

- each module says which one it is, so the USB cable can be in any of them;
- knobs send turns, not positions, so none has an end and a power cycle
  changes nothing;
- every fader and pot is read where it stands the moment Canyon starts, with
  no touch: the instrument is where your hands left it;
- the modules take their lights from Canyon, and step the ones that keep time
  themselves, so the pass lands when the step is heard.

**These are profile revision 2 (Canyon v0.4).** A module still on revision 1
is refused and blinks red: load all six again, once.

They are built on SF-000's Grid frame with an identity of Canyon's own, so the
two instruments can each have a page of the same Grid. On Canyon's page SF-000
hears nothing; on SF-000's page Canyon hears nothing. **The side button is the
switch between instruments.** Canyon's profiles are separate files with their
own names and ids: loading them replaces nothing of SF-000's, and nothing you
change in SF-000's profiles can reach them.

## Load them

Grid Editor 1.6.9 or later, the same as for SF-000 (a profile carries its
helper file inside it).

| Module | Profile |
|---|---|
| top left EF44 | `profiles/Canyon left EF44.json` |
| top middle EF44 | `profiles/Canyon middle EF44.json` |
| top right EF44 | `profiles/Canyon right EF44.json` |
| bottom left EN16 | `profiles/Canyon left EN16.json` |
| bottom middle PBF4 | `profiles/Canyon PBF4.json` |
| bottom right EN16 | `profiles/Canyon right EN16.json` |

1. Choose the page that will be Canyon's. The fourth, where you mapped it on
   the factory profile, is the obvious one.
2. For each module, on that page only: Clear, load its profile, Store. Bring
   the files into the Editor the way you bring SF-000's in.
3. Start Canyon (`./canyon --screen`) and step to that page.

Every module breathes dim red while Canyon is not running, and lights up as it
is let in. Canyon prints one line when the six are in.

If two profiles are on each other's modules (there are three EF44 and two
EN16, and they look alike) Canyon says which, going by where the modules
report they sit. If the same profile is on two modules, both blink red and
Canyon says so; neither is let in until each has its own.

`./canyon --monitor` prints every frame by name. `./canyon --self-test` runs
the host through a whole evening against six imagined modules on the machine
that will play.

## The lights

Four colours, each meaning one thing everywhere:

- **red** is how things stand: a light is as bright as its setting;
- **amber** is what is chosen, or what will strike;
- **green** is a strike landing now, and nothing else;
- **blue** is something waiting on your hand.

Record is red that blinks.

**Each EN16 is one bar of sixteen steps**, a row to a beat, read left to right
and top to bottom, for the voice you last touched on that side (GROUND on the
left and DEEP on the right to begin with). Its lights no longer show the
knobs' settings.

| On an EN16 | What it shows |
|---|---|
| dim red | a step where that voice rests |
| amber | a step where it will strike, at WHEN and ENERGY as they are now |
| faint amber | a step where it half strikes: ENERGY is fading it in or out, or it is one of the ghosts at the top of ENERGY |
| a brighter red, moving | the pass: the step being heard |
| green | the pass on a step that strikes: it is landing now (half as bright for a half strike) |

A bar that differs from the one before (a voice on "2 bars" or "4 bars")
changes exactly on its one: the module is given the next bar ahead of time.

| Light | What it shows |
|---|---|
| WHEN | red, as bright as its rung; **amber** for the voice its side's EN16 is showing; **green** for the length of each strike of that voice; dark when the voice has no place in the bar; **blue** when it is muted; blinking red when its strip is in record |
| TAPE fader | what is under the head: dim red where the strip is empty, brighter where there is sound, **amber** on an attack a strike would fall into. The reels have weight, so it reads the tape as the head coasts to where you put the fader. Blinking red: that strip is in record. Steady red: tape is rolling. |
| a fader or pot, blue, ramping up or down | it is not where Canyon has it: bring it that way until the light comes back |
| PULSE, ROOT, SHADE, CYCLE | as bright as their setting; PULSE blinks while the session is being recorded |
| the middle EF44's four faders | the phrase: the cycle in quarters, the quarter being played a little brighter |
| the PBF4's pots and faders | as bright as their setting |
| STRIKE | breathes until time has started (and while a CHOKE is held, or another machine's clock has said Stop); then beats red on each beat, brightest on the one |
| CHOKE | full while held |
| BACK | brighter when there is something to drop; blue when BACK again would put it back |
| KEEP | slow pulse while held, amber and blinking fast when it is ready to let go; brighter when the place under TRAIL already holds a world |

**The pass is timed to what you hear.** Canyon tells each module the tempo,
where the bar is and how long until the next sixteenth is *heard* (the sound
card's buffers lie between a sample being made and being heard), and the
module steps its own lights from there; it is told again once a beat, so its
own timer never drifts far. If the pass still leads or lags the sound on your
rig, trim it:

    ./canyon --light-offset 12     # the lights 12 ms later; negative for earlier

A lag is the likelier of the two: the message has a wire and a module to
cross that Canyon cannot measure. How bright each kind of light is can be set
without loading the profiles again:

    ./canyon --look 5,45,70,16,110,48

a step at rest, the pass, a step that strikes, a half strike, a strike
landing (each 0 to 127), and how much green there is in amber. Those are also
the starting values. I have not seen any of it on your LEDs.

## Two instruments, one set of faders

The faders and pots are the same physical caps on both pages. Canyon's rule:

- The first time Canyon hears of a fader or pot, where it stands is its value.
- If the Grid comes back from another page and a fader stands somewhere else
  than when Canyon last heard, Canyon does not jump. That fader waits, blue
  and ramping the way to go, until you bring it back through its value. One
  that did not move is simply live. Canyon says how many are waiting.
- A strip put in record takes its fader from wherever it is.

A module that goes quiet for four seconds (another page, a cable) is let go:
anything it was holding down is released. Canyon keeps playing.

## What goes over the wire

Everything is SysEx except the eight TAPE faders:

    F0 7D 43 59 | version | op | role | session (3) | seq (2) | length | payload | check | F7

`7D` is MIDI's non-commercial id; `43 59` is "CY" (SF-000's Grid frames are
`53 47`). The handshake, heartbeats, pacing and reception are SF-000's, kept
exactly as they run on your rig: HELLO, WELCOME, OBSERVE (where the faders and
pots stand), READY, then INPUT; a BEAT every half second, answered; a knob,
pot or fader sends at most one INPUT every 40 ms.

Since revision 2 Canyon also sends four short messages of its own for the
lights that keep time: CLOCK (time is running or not, which sixteenth is next
and how long until it is heard, a sixteenth's length, the swing), GRID (an
EN16's bar: the steps that strike and half strike, for bars of even and of
odd number), STEPS (the sixteenths a WHEN light or STRIKE flashes on) and LOOK
(how bright). About ten of them a second in all while time runs, never more
than two in one five-millisecond service, and a module's bar at most once in
60 ms however fast ENERGY is swept.

The TAPE faders are the exception because a take is drawn from the moment the
fader crossed each of its 127 steps. One frame every 40 ms smears those
moments: in a simulation of a hand moving at an uneven pace, the tape's speed
came out wrong by 3 to 8 percent, against under 2 percent from a message at
every step. A frame at every step is what filled the module's output on your
rig. So each TAPE step goes at once as a plain three-byte controller, as the
factory profile sends it: channel 11, numbers 102 to 109, GROUND to HAZE.
Those are the only plain MIDI messages Canyon's page sends. (If a module's
firmware will not send plain MIDI from a helper file, it falls back to frames
and Canyon says so.)

## Files

| File | What |
|---|---|
| `profiles/*.json` | the six profiles, ready to load |
| `canyon.lua` | the helper inside each of them: a fork of SF-000's helper at its revision 5 (10 December 2026) |
| `make.py` | makes the profiles and `app/GridWire.h` from the helper; `--check` says if either is stale |
| `instances.json` | each profile's own number, so the same six are made every time |
| `cywire.py` | the wire in Python: a second account of it |
| `tests/` | the profiles as they will be loaded, run against the host and engine as they will be built |

To change the helper: edit `canyon.lua`, run `python3 grid/make.py`, rebuild
Canyon, load the six again.

## Checked, and not

Checked here: `python3 -m unittest discover -s grid/tests` (needs `pip install
lupa`, and `./build_tools.sh` first). The six profile files are loaded as they
are into a stand-in for the Grid's runtime (SF-000's, written from Grid Twin's
documents and held against a model of firmware 1.5.8, with plain MIDI added),
and wired to Canyon's real Grid host and real engine: the handshake; every
fader and pot where it stands; every one of the 112 controls reaching its own
parameter and no other; pacing; a take made through the profile; lights;
a page change with a held CHOKE and moved faders; Canyon stopping and starting
under the modules; modules left unanswered; one profile on two modules; two
profiles swapped; the cable in another module. New with revision 2, with the
stand-in keeping a record of every light set and when: the pass lit within
3 ms of when each sixteenth is heard through a sound card 28 ms deep; each
WHEN green exactly as often as its voice strikes; STRIKE beating on the beat;
timers that fire up to 7 ms late never making the pass skip or repeat a step;
a new pace and swing followed; a bar that differs from the one before changing
on its one; a module that comes back from another page keeping time again;
nothing left stepping when Canyon stops. It passes in firmware mode (compact
names only) and with the human names.

Not checked: anything on a module. In particular the two things Canyon's
helper does that SF-000's does not: sending plain MIDI from a helper file
(`gms`, the firmware's name for `midi_send` in Intech's documentation), and
the lights that keep time: how exact a module's timer is, how long a message
takes to reach it, and how the colours and brightnesses look. And on the Mac's side, the MIDI output to the Grid and SysEx
coming in, which this machine has no MIDI system to try.
