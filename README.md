# Canyon

A tape machine that was never built. Eight strips of tape are the only sound
sources; everything else is the echo. An echo slow enough to dance to is
rhythm, one too fast to count is a note, many at once is a room. The six Grid
modules are the whole instrument; a screen is there to learn it by, and to be
put away.

This is v0.5: **chords, and a strip with no body.**

- **SCALE** (the pot that was TRAIL) picks one of seven scales, dark to bright,
  each one note away from the one beside it: Hijaz, Phrygian, Aeolian, Dorian
  at noon, Mixolydian, Ionian, Lydian.
- **RISE and FALL** (the buttons that were KEEP and BACK) walk the chord up and
  down that scale, one degree a press. Both at once: home. On the Grid the one
  that is the shorter way home is amber; at home neither is.
- **ROOT** is still the key. **SHADE** is now how the chord is filled in: home
  is bare fifths; to the right a triad, a sixth, a seventh, an added ninth,
  with the third the scale gives that degree; to the left it hangs open (sus
  two, sus four, then each with a seventh). Every chord is tuned pure against
  its own root.
- **The bottom tenth of RING takes a voice's body out**: at the very bottom
  you hear the tape and its echo alone. For a voice on a strip (LINE suits
  one), or anything else that should not ring.
- TRAIL, the kept places, KEEP and BACK's old job are gone from the
  instrument. A restart is still where you stopped.

Nothing to reload: the profiles are v0.4's (revision 2).

What came with v0.4: **the Grid's lights, redone.** Red is how things stand, amber is
what is chosen or will strike, green is a strike landing, blue is something
waiting on your hand. Each EN16 is one bar of sixteen steps for the voice you
last touched on its side: amber where it will strike at WHEN and ENERGY as
they are, with the pass running through it as a brighter red, green where it
lands. The modules step those lights themselves, timed to when each sixteenth
is heard; `--light-offset MS` trims that against your ears and `--look` sets
how bright. `grid/README.md` has the whole table.

**Load the six profiles again, once** (they are revision 2; a module on the
old ones is refused and blinks red). Also in v0.4: the screen says "Cycle:
1 bar" under a WHEN whose rung is longer than the cycle ("4 bars" in a cycle
of one bar comes round every bar).

What came with v0.3:

- **Canyon's own Grid profiles** (`grid/`). Load six files onto one page of
  the Grid and there is nothing to map: the cable can go in any module, the
  knobs have no ends, every fader and pot is read where it stands, and the
  Grid lights up. SF-000 keeps its own pages; the side button switches.
- **Recording the session**: hold PULSE's knob.
- **MIDI clock**, sent or followed.
- **Three ways to start**: the last session, the default sounds, or your own
  samples from a folder.

v0.3.1 is v0.3 with one fault put right. In v0.3 any movement of the TRAIL
pot, even one step, swapped a take you had not kept for the kept tape; and
because the profiles read every pot when Canyon starts, a restart threw away
the knobs turned and the takes made since the last KEEP. Now a take rides
along the trail as a turned knob does, and a restart is where you stopped.
Nothing else changed: the sound, the profiles and the wire are v0.3's.

What was checked, and how, is at the end. The new lights have met no real
module yet.

## Build and run (Mac)

    xcode-select --install     # once, if you have never built anything here
    ./build.sh                 # about a minute
    ./canyon --self-test       # the Grid host and the map, against an imagined Grid, on this machine
    ./canyon --list            # sound cards and MIDI ports it can see
    ./canyon --screen          # play, with the screen open in a browser

It picks the Babyface if one is connected (`--device NAME` otherwise), records
from input 1 (`--input N`), and looks for a MIDI port with "Grid" or "Intech"
in its name (`--midi NAME`), in and out. The first time it uses the input,
macOS will ask Terminal for microphone permission.

## The Grid

**With Canyon's profiles** (the way to play it): see `grid/README.md` for
which file goes on which module, what the lights mean, and how Canyon and
SF-000 share the faders. In short: load the six on one page, start Canyon,
step to that page. Canyon says when the six are in.

**On a page still on Intech's factory profile** Canyon can also be played
through a map, as v0.1 and v0.2 were: `./canyon --map` (two knobs and two
checks) or `./canyon --learn` (every control once, in the order it names
them; Ctrl-C saves nothing). That route has the limits found on the real rig
on 10 December 2026: the map belongs to one page; it belongs to the module the
USB cable was in when it was made; the knobs are positions from 0 to 127 that
begin again at 0 with every power cycle (so `--encoders absolute`, and wind
them up first); and a fader is unknown until it moves. `./canyon --monitor`
prints whatever the Grid sends, either way.

## Starting

    ./canyon                      # where the last session stopped: tapes, knobs, kept places
    ./canyon --default            # the eight starter sounds, everything as first made
    ./canyon --samples FOLDER     # your own sounds, one file to a voice

`--samples` reads WAV, AIFF, FLAC and MP3. A file with a voice's name in its
own name (ground, knock, snap, dust, deep, bed, line, haze, as a word) goes to
that voice; the rest fill the voices still empty in the order you would sort
them ("2 hat" before "10 crash"). Voices left over keep their starter sound,
and Canyon prints what went where.

A strip holds two seconds at full quality. A longer sound is laid on slower,
as a slow pass of the fader would lay it, and keeps less top end: four seconds
about half of it, eight about a quarter. Past eight seconds the rest of the
file is left off (`--sample-seconds N` to change that, up to the tape's own
limit of 80). Silence at the head of a file is taken off. Tape speed follows
the pulse, so a sound plays at its own speed at 120, or at the tempo in its
name if it has one ("break 132bpm.wav").

A plain start is where you stopped: the knobs you had turned and the takes
you had made come back as they were. The chord starts at home; the SCALE pot,
like every pot and fader, is read where it stands.

`--default` and `--samples` never write over the last session: its files are
moved into a folder beside the others ("set aside", with the date) and Canyon
says where. Start plain after that and you are in the new session.

## Recording the session

Hold PULSE's knob for half a second: what comes out of Canyon is recorded
from that moment, as 24-bit stereo WAV at the sound card's rate. Hold it
again to stop. On Canyon's profiles PULSE's light is red while tape is
running; on the screen PULSE says so and the top line counts the time.

    ./canyon --record             # record the whole run, from start to Ctrl-C
    ./canyon --sessions FOLDER    # where recordings go (default: a folder called sessions, here)

Files are named by date and time. The file on disk is made true every two
seconds, so a crash or a pulled plug costs seconds and not the session. A
recording past about two hours carries on in a second file ("... part 2.wav")
and the files join end to end, sample for sample: a WAV cannot describe more
than four gigabytes, and an eight-hour set is eight.

## MIDI clock

    ./canyon --clock-out          # Canyon makes a MIDI port, "Canyon clock"; pick it as the clock source elsewhere
    ./canyon --clock-out OXI      # or send to the MIDI output whose name contains OXI
    ./canyon --clock-in OXI       # follow the clock arriving at the MIDI input whose name contains OXI
    ./canyon --clock-in virtual   # or make a port, "Canyon clock in", for another program to send to

**Sending.** 24 ticks to the beat, made from the engine's own samples and sent
at the moment each is heard, so the clock cannot drift from the sound. Start
goes out on the first STRIKE (and Stop, then Start, on a STRIKE out of a
CHOKE, which is when Canyon's time begins again). A STRIKE on the running
pulse renames the one and leaves the clock alone. Stop goes out when Canyon
quits. Nothing is sent before the first STRIKE.

**Following.** Canyon's pulse locks to the ticks within three of them and
then rides through their jitter. PULSE shows the tempo and cannot change it.
The other machine's Start is the one, and starts Canyon; its Stop stops the
strikes and lets the echoes ring; Continue carries on. STRIKE still works at
any time, and puts the one on the other machine's own sixteenth nearest your
finger. If the ticks stop without a Stop, Canyon carries on at that tempo and
PULSE is the knob's again. Tempo is tuning here, so a followed tempo moves the
pitch as PULSE would.

`--clock-offset MS` is for lining up by ear: Canyon allows for the sound
card's buffers by itself, but not for whatever the card adds beyond them.
Raise it if Canyon is heard late against the other machine; lower it (below
zero if need be) if early.

## The screen

Canyon has no screen of its own and is meant to be played without one. While
you are learning it, it will show you what its hands are doing:

    ./canyon --screen          # opens the page; or open http://localhost:7373 yourself

The page is laid out like the Grid: six modules, every control where it sits
on the desk, and under each one what it is set to in the instrument's own
terms (WHEN as a place in the bar, TIME as a note value, RING in seconds, the
tempo with the pitch it makes). It only shows. Nothing on it can be clicked,
and it is served to this machine and no other.

- A voice's name lights each time it strikes, and dims while it is muted.
- A **dashed** fader or pot is one Canyon has not felt since it started. It is
  sounding at the value shown, not where your hand left it. Move it and it
  turns solid.
- Beside each TAPE fader is the strip itself: where the sound is, white ticks
  where attacks begin, and a pointer where the head is parked.
- **Red** is a strip in record. The stretch you have rolled over fills in as
  you push. After a take the fader reads "loose", and a ring on its track
  shows where to bring it to pick the tape up again.
- Under WHEN, "Energy: beat" means ENERGY is holding that voice to a coarser
  level than its knob asks for. Under TIME, "loop" or "note" is what GEAR has
  made of that echo.
- SCALE names the scale and the chord standing on it ("Dorian", "chord bIII");
  the seven squares above it are the seven scales, the one in use marked.
  FALL and RISE say where a press would take the chord ("to ii", "to IV").
  Under RING, "body 40%" and "no body" are the bottom tenth of the knob.
- The top line has the tempo and the root it makes, how hard the output is
  being held, and the last thing Canyon said (the lines the terminal prints).

`--no-screen` serves nothing and `--screen-port N` moves it. To change how the
page looks, copy `app/screen.html` to `screen.html` in Canyon's data folder
(`~/Library/Application Support/Canyon/`) and edit the copy: it is served
instead, with no rebuild.

## The surface

Top row, three EF44. Bottom row, EN16, PBF4, EN16.

**Left and right columns: eight voices**, one per vertical strip. Struck on
the left: GROUND, KNOCK, SNAP, DUST. Sung on the right: DEEP, BED, LINE, HAZE.

| Control | Where | What it is |
|---|---|---|
| WHEN | EF44 knob | Which level of the bar this voice strikes on: off, cycle, 4 bars, 2 bars, 1 bar, 1 bar off, half, half off, beat, beat off, eighth, eighth off, sixteenth. One click, one place. |
| TAPE | EF44 fader | The strip. Still: where strikes start. Moving: scrub. In record: the tape itself. |
| TIME | EN16 row 1 | Length of this voice's echo loop, sticky at clean ratios of the sixteenth. Turning it swoops the pitch. Press: fall into the nearest clean ratio. |
| RETURN | EN16 row 2 | How far the echoes reach toward this voice's next strike. About 60% just fills the gap, 80% holds the loop, above that it blooms. |
| RING | EN16 row 3 | How long the body rings. |
| PRESENCE | EN16 row 4 | Tape against the head. From the top the strike recedes and darkens; the bottom third is the echoes alone; the bottom is silence. Press: this voice stops striking and its echoes ring out. Press again: back on its next strike. |

**Centre column: the world.** Four sub-columns.

| | strike | body | air | time |
|---|---|---|---|---|
| EF44 knob | PULSE 60 to 180 (hold: record the session) | ROOT: the key (hold: home) | SHADE: how the chord is filled in (hold: home) | CYCLE 1 to 64 bars |
| EF44 fader | ENERGY | WEIGHT | LIGHT | TENSION |
| PBF4 pot | FEEL | GEAR | DRIFT | SCALE |
| PBF4 fader | TOUCH | HEAT | SPACE | MEMORY |
| PBF4 button | STRIKE | CHOKE | FALL | RISE |

- **ENERGY** is the deepest level any voice may strike. Bottom: only the
  cycle's one. A third up: the bar. Two thirds: the beat, with a wide flat
  spot because four to the floor is home. Nine tenths: sixteenths. The top
  tenth ghosts everything one rung deeper. Because RETURN is reach, the echoes
  lengthen as strikes thin out.
- **WEIGHT** and **LIGHT** have a wide flat middle that means "leave it
  alone". WEIGHT down sweeps the lows away; up raises the head bump under the
  kick. LIGHT down closes the top; up adds air. They can meet, never cross.
- **TENSION** is print-through: ghosts of each strike arrive early, more and
  more toward the end of the cycle, while the lows are held back and paired
  tones beat against each other in time. It lets go on the cycle's one. In the
  top tenth it does not let go until you hit STRIKE or pull it down.
- **FEEL** is swing, then drag.
- **GEAR** is the speed of every echo loop. Noon is 1:1 and wide. Left: 3/4,
  2/3, 1/2. Right: 3/2, 2, 3, 4, and then the last stretch, where loops get so
  fast they become notes. It takes the high voices first and GROUND last.
- **DRIFT** is the motors disagreeing: echoes smear, pitch breathes, the head
  wanders on the sung voices' strips.
- **TOUCH** has a flat middle too. Down: the transport takes time to come up
  to speed, so strikes swell in. Up: a yank, so the kick sweeps further and
  the high voices bite. It is also how heavy the reels feel when you scrub.
- **HEAT** is how hard everything hits tape. The top tenth lets the bodies
  hear each other.
- **SPACE** is the room, and extra play heads on every loop at uneven places.
- **MEMORY** is how long everything remembers. Middle is as written. The top
  tenth holds every loop.
- **STRIKE** starts time (nothing sounds before the first one). After that it
  renames the nearest beat as the one without moving the grid. Out of a held
  CHOKE it restarts time exactly where your finger lands: that is the drop.
- **CHOKE**, held: lifters up. Silence, the loops empty, the bodies are damped.
- **SCALE** picks the scale built on ROOT's key: seven places, dark to bright,
  Hijaz, Phrygian, Aeolian, Dorian (noon), Mixolydian, Ionian, Lydian. Each
  is one note away from the one beside it.
- **RISE** and **FALL** walk the chord up and down that scale, one degree a
  press, past any degree a chord cannot stand on (the diminished one). What is
  ringing is retuned where it rings. Both pressed together: home.
- **SHADE** fills the chord in. Home is bare fifths. Right: triad, sixth,
  seventh, add nine, with the third the scale gives that degree. Left: sus
  two, sus four, seventh sus two, seventh sus four.
- **RING**, per voice, is how long its body rings; its bottom tenth fades the
  body out, and at the very bottom the tape and its echo are all there is.

## Tape

- **Play.** A strike plays the strip from wherever the fader left the head.
  Parked near an attack, it falls into it. The starter tapes are bar-long
  phrases cut at 120, so different places on the fader are different hits.
- **Scrub.** Move a fader and the tape moves under the head: pitch and
  loudness follow your speed, and where you stop is where strikes start.
- **Record.** Hold the knob above the fader for half a second. That voice
  goes silent: that is how you know. Push the fader up and the tape rolls,
  recording the input, for as long as you take. A two-second push is full
  fidelity; every doubling of the time loses an octave of top. Reach the end
  and the take is in, playing from its start. The fader does nothing until
  you bring it back down to where the take began, as you would rewind.
- Stop short and pull back: the pull back is a silent rewind, and the next
  push layers on top. A short press of the knob ends it at any time; left
  alone for three seconds it ends by itself (fifteen if the tape never moved).
- Park the fader at the top before holding the knob, then pull down: the
  take is laid backwards.
- Every take is levelled for the voice it lands in, so a click and a drone
  both arrive at a sensible volume. Takes are saved as they happen.

Your own files can be the tapes from the start: see Starting, above.

## Tempo is tuning

The root is the beat rate times 24, so the instrument is in tune with itself
at any tempo and in concert pitch only at some: 109 (F), 116 (F sharp), 122 or
123 (G), 130 (G sharp), 138 (A), 146 (A sharp), 154 (B), all within about 7
cents. ROOT moves through twelve places a pure fifth apart. SHADE is nine
just-intonation chords with bare fifths in the middle. The kick always lands
on the root or the fifth, whichever falls between 43 and 64 Hz.

## Without the hardware

    ./canyon --play scores/tour.txt --screen      # the tour played live: watch every control move as you hear it
    ./canyon --render scores/tour.txt tour.wav    # play a written score to a file
    ./canyon --self-test                          # the map and the Grid host against an imagined Grid
    ./build_tools.sh
    ./build/canyon-tests                          # the engine, the screen, the Grid host, the clocks
    ./build/canyon-apptests                       # the recorder, sounds from a folder, clock against sound
    python3 -m unittest discover -s grid/tests    # the real profiles against the real host (pip install lupa)

`scores/` has the scores I used; the format is at the top of `tools/Script.h`.

## First minutes with v0.4's lights

1. Load the six profiles again (`grid/README.md`), `./build.sh`, start Canyon.
2. STRIKE, and watch the left EN16: GROUND's four beats amber, the pass
   running through them. Does the green land with the kick? If the lights
   trail the sound, start with `--light-offset -10` and work from there; if
   they lead it, a positive number.
3. Touch any knob or fader of another voice: its bar takes over that side's
   EN16 and its WHEN turns amber. Sweep ENERGY and watch the bar fill and
   empty.
4. If anything is too bright, too dim or the wrong shade, `--look` changes it
   without loading profiles again.

What I most need to hear back: whether the pass sits on the beat and what
offset made it so; whether it ever skips or stutters; whether the four
colours read at a glance.

## First hour with v0.3 on the real thing

In this order, because each depends on the one before:

1. `./build.sh`, then `./canyon --self-test`. If either complains, send me
   what it says: this version has not been compiled on a Mac.
2. Load the six profiles on Canyon's page (`grid/README.md`). With Canyon not
   running, every module should breathe dim red.
3. `./canyon --monitor --screen`, and step to that page. You should see six
   HELLO lines (each should end "tapes plain" on the two outer EF44), then
   "hands: all six modules are in". The screen's faders should all be solid,
   at the heights of the real ones.
4. STRIKE. Turn a knob slowly, then fast. Move a TAPE fader and watch its
   light read the tape. Hold a WHEN and make a take.
5. Step to an SF-000 page and back. Canyon should say the Grid went quiet,
   then that it is back, and how many faders are waiting.

What I most need to hear back: whether the modules come in at all; whether
the lights read (the colours are a guess); whether the TAPE faders arrive
when moved fast; how the knobs feel.

## What is and is not checked

Checked here, on Linux, with g++ 13 and clang 18:

- `canyon-tests`, 276 checks. The engine as before (silent until STRIKE;
  identical runs identical to the sample; never past -1 dBFS under a storm of
  every control; takes, backwards takes, silent rewind; KEEP, TRAIL, BACK;
  STRIKE, CHOKE, mute; levelling; the screen told the truth). New: the Grid
  host against six imagined modules through a whole evening; the hold on
  PULSE; clock out (ticks exactly 1000 samples apart at 120, smooth through a
  tempo change, Stop and Start when time begins again); clock in (locked in
  three ticks, sixteenths within 0.25 ms of the true ticks through half a
  millisecond of jitter either way, a tempo change followed, Start, Stop,
  Continue, a clock that goes away). New in v0.3.1: a take and a turned knob
  that were not kept come through a TRAIL pot moving by one step, a walk to
  a world holding the same tape, and a restart with TRAIL read where it
  stands; BACK and BACK again work the same after a restart as before it.
  These 32 checks fail in twelve places on v0.3's engine.
- Every score in `scores/` renders byte for byte what v0.2 rendered: none of
  this changed the sound.
- `canyon-apptests`, 52 checks: the recorder (what was played is what is on
  disk; the file true while still recording; files that join end to end; a
  flooded disk counted, not hidden), sample files (WAV 16, 24, 32 and float,
  one channel to six, 44.1 to 192 kHz, AIFF, FLAC, MP3, made here with
  ffmpeg), which file goes to which voice, the last session set aside, and
  the whole clock chain: one Canyon sending and a second following, on two
  simulated sound cards that disagree about a second, heard within a
  millisecond of each other, through a tempo change and a restart.
- `grid/tests`, 33 tests: the six profile files as they will be loaded, their
  Lua run in a stand-in for the Grid's runtime, against the real host and
  engine (`grid/README.md` says what is modelled).
- The whole app under the thread sanitizer for twenty seconds with a score
  playing, a recording running, the clock sender going and the screen being
  watched: no reports.
- The app itself, on a silent sound card: `--samples` on a folder of mixed
  formats, `--default` setting a session aside, `--record` writing a 24-bit
  file of the right length, the screen showing a recording.

On the real rig, 10 December 2026 (v0.1 and v0.2, factory profile): it built
on the Mac, heard the Grid, mapped it and played; moving the USB cable to
another module, and a power cycle, each broke it in the ways described above.

Not checked, and I cannot check from here:

- **v0.3 on a Mac at all.** New in the build: MIDI output, SysEx in, virtual
  MIDI ports, audio file decoding, one macOS-only call (a thread priority for
  the clock sender).
- **Anything on a Grid module**: the profiles loading, plain MIDI from the
  helper, the lights.
- **Real MIDI ports.** This machine has no MIDI system, so the clock was
  proved against simulated time, not against an OXI.
- How any of it sounds. I can measure a render but not hear it.

## Not in v0.3

More than one input, stereo takes, fine-resolution reads of fast scrubs,
MIDI Song Position (a follower joins on the beat, not at a bar number),
recording in anything but 24-bit WAV, loading samples while Canyon runs, and
feeding a body's ring back into its loop (it howled on paper; it wants ears).
Tapes from a session are never freed until you quit: about 0.4 MB a take.

## Files

    engine/    the instrument (C++17, no dependencies)
    app/       sound card and MIDI (miniaudio, RtMidi); the Grid host (GridHost.h); the screen (Screen.h serves
               screen.html); the recorder, sounds from a folder, the clocks (Recorder.h, Samples.h, Clock.h)
    grid/      Canyon's own Grid profiles, what makes them, and their tests (README.md there)
    tools/     offline renderer, tests, analysis scripts
    scores/    written performances
    docs/      DESIGN.md: how it works and why, and what three critics changed
    third_party/  miniaudio 0.11.22 (public domain or MIT-0), RtMidi 6.0.0 (MIT-style); licences beside them
