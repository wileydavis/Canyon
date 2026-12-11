# Canyon on the Grid: its own profiles

Six Grid Editor profiles, one for each module, that put Canyon's own small
program on a page of the Grid. With them loaded there is nothing to map and
nothing to remember about pages, cables or knob positions:

- each module says which one it is, so the USB cable can be in any of them;
- knobs send turns, not positions, so none has an end and a power cycle
  changes nothing;
- every fader and pot is read where it stands the moment Canyon starts, with
  no touch: the instrument is where your hands left it;
- the modules take their lights from Canyon.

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

Every module breathes dimly in its own colour while Canyon is not running, and
lights up as it is let in. Canyon prints one line when the six are in.

If two profiles are on each other's modules (there are three EF44 and two
EN16, and they look alike) Canyon says which, going by where the modules
report they sit. If the same profile is on two modules, both blink red and
Canyon says so; neither is let in until each has its own.

`./canyon --monitor` prints every frame by name. `./canyon --self-test` runs
the host through a whole evening against six imagined modules on the machine
that will play.

## The lights

Each module glows its side of the instrument: the struck voices warm (left
EF44, left EN16), the sung voices cool (right EF44, right EN16), the middle
pale. Two colours mean one thing each, everywhere: **red is record, blue is a
fader or pot waiting to be brought back.**

| Light | What it shows |
|---|---|
| any knob | as bright as its setting |
| WHEN | dark when the voice has no place in the bar; drained to grey when it is muted |
| PRESENCE | drained to grey when its voice is muted |
| TAPE fader | what is under the head: dim where the strip is empty, a glow where there is sound, bright on an attack a strike would fall into. The reels have weight, so it reads the tape as the head coasts to where you put the fader. |
| WHEN and TAPE of one voice | slow red pulse: that strip is in record. Steady red: tape is rolling. |
| a fader or pot, blue, ramping up or down | it is not where Canyon has it: bring it that way until the light comes back |
| PULSE | steady red while the session is being recorded |
| STRIKE | breathes until time has started (and while a CHOKE is held, or another machine's clock has said Stop); then flashes on each beat, brighter on the bar, brightest on the one |
| CHOKE | full while held |
| BACK | brighter when there is something to drop; blue when BACK again would put it back |
| KEEP | slow pulse while held, fast blink when it is ready to let go; brighter when the place under TRAIL already holds a world |

The colours are three numbers each at the top of `canyon.lua` (WARM, PALE,
COOL). I have not seen them on your LEDs.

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
profiles swapped; the cable in another module. It passes in firmware mode
(compact names only) and with the human names.

Not checked: anything on a module. In particular the two things Canyon's
helper does that SF-000's does not: sending plain MIDI from a helper file
(`gms`, the firmware's name for `midi_send` in Intech's documentation), and
the colours. And on the Mac's side, the MIDI output to the Grid and SysEx
coming in, which this machine has no MIDI system to try.
