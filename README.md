# Canyon

A tape machine that was never built. Eight strips of tape are the only sound
sources; everything else is the echo. An echo slow enough to dance to is
rhythm, one too fast to count is a note, many at once is a room. The six Grid
modules are the whole instrument; a screen is there to learn it by, and to be
put away.

v0.12.1 (12 December): **faders no longer jump to the bottom and back, and
reach the end. Load the six profiles again** (revision 5). The Grid helper
wrote each fader's and pot's light level into the control's value register,
as SF-000 writes its target there. On the hardware the next move reads that
register and is measured against it, so a light that changed while the hand
moved was sent as the fader's place (a TAPE light reads the tape under the
head and changes all the time: the TAPE faders jumped toward the bottom and
back; the PBF4's did when their lights changed), and a fader whose register
held its light's level never reported reaching that place (stopping short of
the bottom). Nothing writes a control's value now (`grid/tests`: no value
register is ever written).

v0.12 (12 December): **the head is where the TAPE fader is. Load the six
profiles again** (`grid/profiles`, revision 4: until then each module is
refused with a line saying so). Two things. The reels were heavy: the head
eased toward the fader over 0.15 to 0.8 s (TOUCH) and ran at most 8 times
tape speed, so a jump across the strip took the better part of a second. Now
it eases over 2 to 10 ms and runs up to 120 times speed: a jump across the
strip lands in about 20 to 60 ms, and a hand going back and forth four times
a second is followed within about a thirtieth of the strip (checked in
`canyon-tests` group 22). TOUCH still shades how heavy the reels feel, only
much lighter. And the TAPE faders sent plain MIDI controllers, which carry no
number, so a late or doubled one was taken for where the hand was: that was
the fader jumping up and down as you went back and forth. They now send
numbered frames like every other control, at most one every 6 ms and always
the last, so anything late is dropped.

v0.11 (12 December): **six bodies for every voice.** Press a voice's RING
knob, on the Grid or on the screen, and its tape plays into the next body:
its own (kick, drum, crack, shimmer, sub string, strum, arp, glass), then
bell (modes on the chord's tones), string (root and fifth, dark in the lows
and bright in the highs), metal (six partials on no chord, each a pair a
hair apart: plate, gong), wood (a bar's three modes, damped hard: RING sets
how hard, from a thud to a log), tape (no body at all), and round again.
RING still sets how long it rings. On the Grid RING is red on the voice's own
body, amber on another, and dark on tape; on the screen RING's value names
the body. Changing over fades the old body out and the new one in, in a few
milliseconds. Each body is levelled on each voice against the voice's own
(`tools/bodies.sh` measures it). The session keeps each voice's body, and so
does a saved set (`bodies.txt` beside the sounds). (The engine's old KEEP and
TRAIL code, switched off since FALL, RISE and SCALE took their places, would
carry bodies too if it were ever switched back on.) Scores can say `4 body HAZE string`. No profiles to load.
Three renders of HAZE, KNOCK and BED going through the six were sent in the chat (`deliver/bodies`, not kept in the repository).

v0.10 (12 December): **echoes you can hear.** Two things kept them faint.
An echo longer than the gap between a voice's strikes (a bar of echo on a
voice struck every beat: a polyrhythm) lost RETURN's whole reach on every
trip: KNOCK with a 6/16 echo struck every quarter came back 32 dB down, so
not at all. Such a loop now loses it over three trips at least (7 dB a trip
at RETURN 60). And a strike went onto the loop the quieter the higher RETURN
was (at 80 the first echo was 29 dB under the strike; at 60, 13): now it
goes on whole until the loop begins to hold, and a holding loop still levels
itself. Long loops darken to 2.6 kHz, not 1.5. `canyon-render --loops`
prints each voice's loop, gap and return a trip.

v0.9 (12 December): **closer to the hand. Load the six profiles again**
(`grid/profiles`, revision 3: until then each module is refused with a line
saying so). The modules now send a knob, pot or non-TAPE fader at most every
20 ms instead of 40, so in a fast move the sound hears the hand at most 20 ms
late instead of 40 (the first touch after a rest goes at once, as before).
The engine follows the first step of a move at once: it used to glide into
it over up to 150 ms, taking the time since the hand's last move for its
pace. Knobs settle in 8 ms instead of 15. The TAPE head jumps to the fader
on the first step after a rest and glides at most 25 ms between steps (it
was up to 150 ms; that was the white bar lagging). On the screen a TAPE
fader is drawn exactly where the hand has it, and the rest are eased over
under two frames.

v0.8 (12 December): **the desk reads quieter and moves smoother.** Each knob
and fader is labelled with its own name only (WHEN, RETURN, TAPE: the column
says whose) and its value only. Turn a knob or move a fader, on the screen or
on the Grid, and a box with its name, value and what that means rises over
it for a moment, as in SF-000. Knobs and faders are drawn where the browser
screen drew them (a stepped knob at its step) and eased there, at 60 frames
a second, instead of jumping to each new reading. While the session is
recorded a red RECORDING sign with the running time stands at the head of
the window. And the app has an icon (`assets/icon.png`, drawn by
`assets/make_icon.py`).

v0.7.1 (after fifteen minutes on the real Grid, 11 December, and an outside
audit of v0.7): when the Grid goes to another page, or goes quiet altogether,
the foot of the window now says so (it had only gone to the log, and the Grid
looked frozen); starting and stopping a recording takes its turn with the
other writers to the engine; what JUCE itself reports, its MIDI errors among
it, lands in the log; a second module on one profile now takes twelve
foreign heartbeats in eight seconds to be believed, not six in six. Still
open from the audit, not yet done: a release that is overtaken by a later
frame is dropped and can leave a press held; a failed MIDI output is not
retried while the input stays; file workers can outlive a slow quit; a NaN in
an imported file poisons the sound; old tapes are kept until exit.

This is v0.7: **the app is EchoT8pe**, and what could be found of why v0.6
kept losing the Grid on the Mac is taken out. (Found from here, by reading and
by reproducing it: it has not yet been run on the Mac. "What is and is not
checked" says exactly what stands on what.)

    git pull
    ./build_app.sh
    open build-app/EchoT8pe_artefacts/Release/EchoT8pe.app

- **The name.** The app, its window, its menus and its bundle are EchoT8pe,
  and it wears a name plate on the front of its case, at the left (SF-000's
  own badge, on the front because this case has no room on top). The
  instrument inside is still the one this repository calls Canyon: the
  engine, the Grid profiles (revision 2 then; revision 3 since v0.9),
  the command-line player and the session folder keep that name.
  `build_app.sh` takes away the app it built under the old name.
- **The Grid stalling, coming back with blue lights, and "hands: ..." at the
  foot of the window** (v0.6 on the Mac, 11 December). Three things in the app
  were not as the command-line Canyon has them, and one thing in both was
  brittle:
  - The app opened every MIDI input with "Grid" in its name. It now opens
    one, the one that is there in both directions under one name, as the
    command-line Canyon does. Two inputs carrying the same modules hand every
    frame over twice.
  - A frame that arrived twice, or after the one that followed it, was held
    against its module: four in six seconds and Canyon took it for a second
    module on the same profile and refused it for three seconds (that is the
    "same profile is on two modules" line, the module going dead, and its
    faders waiting in blue when it came back). A hand busy on a control could
    bring that about by itself on a busy Grid. Late and doubled frames are
    now simply left out, as SF-000 leaves them out. Two modules that really
    share a profile are still found, by their heartbeats.
  - A module whose READY was lost on the way in sat there beating, lit by
    nothing and heard by nobody, until the page was changed. It is now taken
    in on its next heartbeat, or asked to begin again.
  - A module is asked to say HELLO again at most once a second, and is not
    welcomed twice for two HELLOs in a breath: its output holds five frames
    or so, and a run of them was what the Grid Editor's debugger showed as
    `#stdoFull`.
  - The app's three threads now take turns writing to the engine, as the
    command-line Canyon's do.
- **Nothing a hand does is said at the foot of the window any more.** What
  the command-line Canyon prints as it goes (a take, a mute, a chord, a
  module coming in) is written to a log: Setup > Show the log
  (`~/Library/Logs/EchoT8pe/EchoT8pe.log`). The log also counts what passes
  to and from the Grid every ten seconds when anything is amiss. The foot of
  the window answers what was asked at the screen (a menu, a dropped file)
  and says when a module needs a hand (the wrong profile on it).

"The app", below, has the rest. The command-line Canyon plays the same
engine, looks for the same Grid and keeps the same session, so run one at a
time (the app says so at its foot if it finds the other running).

What came with v0.6: **the app.** Canyon with a window: the six modules as
they sit on the table, in 3D, drawn by SF-000's stage in its four looks (lit,
green outline, red outline, day outline). Every knob, fader and button is
where it is on the Grid, its light is the light the Grid's own is told to be,
and what it is set to is printed under it. The hand on the screen does what
the hand on the module does. Sets of sounds load from a menu or by dropping
them on the window.

What came with v0.5: **chords, and a strip with no body.**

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

What was checked, and how, is at the end.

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

## The app

    ./build_app.sh             # the first time it fetches JUCE 8.0.4 and takes a few minutes
    ./build_app.sh check       # optional: the app's own checks (its window opens for a few seconds; no sound, no Grid)
    open build-app/EchoT8pe_artefacts/Release/EchoT8pe.app

EchoT8pe opens where the last session stopped, on the Babyface if one is
connected (Setup > Sound card otherwise; the choice is remembered), at 48 kHz
with a 128-sample buffer, recording from input 1. It finds the Grid by name,
when it starts and whenever one is plugged in: one MIDI port in, and the port
of the same name out. The line at the foot of the window says what it found.
The first time, macOS asks for microphone permission (and once more now that
the app has a new name).

**The foot of the window and the log.** The line at the foot answers what you
asked for at the screen (a menu, a dropped file, the R key) and says when
something needs doing: a module on the wrong profile, another Canyon running.
Nothing a hand on a control brings about is said there. All of that (takes,
mutes, chords, modules coming and going) goes to the log, each line with the
time: Setup > Show the log, or `~/Library/Logs/EchoT8pe/EchoT8pe.log`. Every
ten seconds in which modules came or went, the wire lost or shuffled frames,
or more passed than the Grid carries well, the log also has a line counting
what went each way, by kind.

**The desk.** The six modules are laid out as on the table: three EF44s along
the back, EN16, PBF4, EN16 in front. A control's name is printed in front of
it and what it is set to under that, in the words the browser screen uses.
Its light is what the Grid's is: red how things stand, amber chosen or about
to strike, green a strike landing, blue waiting on your hand; each EN16 is
one bar of sixteen steps for the voice last touched on its side.

**The strips of tape** stand beside the eight TAPE faders: the sound on each
from its start (bottom) to its end (top), a slice as wide as it is loud, and
a line across where the head is. A slice's colour is what is in it: **lows
red** (under 200 Hz), **the middle green**, **highs blue** (over 2.5 kHz),
mixed by how much of each there is. So a kick is red, a bass line orange to
yellow, a voice or a chord green, a snare pale, a hat blue, hiss pale blue,
noise with everything in it white; and a sound laid on slowly, which has lost
some of its top, has less blue. Where the tape is silent its line is grey.
The outline looks keep these colours (on paper they are deeper). A strip in
record goes dim, and the stretch the take has covered so far is red.

**The hand.** Drag a knob up or down to turn it (five points of travel to a
detent); click it for a short press, hold it for a held one. Drag along a
fader and its cap goes to the pointer. Click a button. Space is STRIKE.
Drag anywhere else to turn the eye round the instrument (shift-drag slides
it, the wheel comes closer); 1, 2, 3 are TOP, PLAYER and HERO. L steps
through the looks, F is full screen, R records the session.

**Looks** (View menu). The outline looks draw their lines a little finer than
SF-000's and with less glow (0.85 and 0.6 of its); "Outline: finer / heavier
lines" and "less / more glow" change that, and it is remembered.

**Sets** (Sets menu). A set is a folder of up to eight sound files, one to a
voice: a file with a voice's name in its own name goes to that voice, the
rest fill the voices left in order (WAV, AIFF, FLAC, MP3; the rule and the
two-second strip are under "Starting"). Folders in `~/Music/EchoT8pe/Sets`
are listed in the menu (if there is a `~/Music/Canyon` from before the name
and no `~/Music/EchoT8pe`, that one is used where it is: rename it when you
like); "Open a folder of sounds" takes one from anywhere; "Save
these tapes as a set" writes the eight strips out as eight files. Or drop a
folder on the window. **One sound file dropped on a voice**, on its strip or
any of its controls, goes on that voice; several go on that voice and the
ones after it. All of it while it plays: a new tape comes in as a take does.

**Session** (Session menu). "Record the session" (R, or hold PULSE's knob)
writes what you hear to `~/Music/EchoT8pe/Sessions`. The session itself,
tapes and knobs, is written every twenty seconds and when you quit (to
`~/Library/Application Support/Canyon`, which the command-line Canyon shares).
"Start afresh next time" sets it aside (a folder beside it, not deleted) and
begins from the starter sounds the next time EchoT8pe is opened.

**Setup.** The sound card, "Find the Grid", the Grid's lights 5 ms earlier or
later against the sound (remembered, as `--light-offset` is not), and "Show
the log".

**The name plate** is on the front of the case, at the left: seen from the
player's seat and the hero's corner, edge on from straight above.

Remembered between runs, in `app.settings` beside the session: the look, the
view, the outline's lines, the window, the sound card, the lights' offset.

**Not in the app yet**: MIDI clock, sent or followed (the command-line
Canyon has both); choosing the input; the glow under the case beating with
the kick. With no sound card at all the desk is drawn but stands still.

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

## First minutes with the app

1. `git pull`, then `./build_app.sh`. If it does not build, the last twenty
   lines it prints are what I need.
2. `./build_app.sh check`: its window opens for a few seconds and closes, and
   it prints "76 checks, 0 failed", or which ones did.
3. Open it with the Grid plugged in. The line at the foot of the window should
   name the Babyface and the Grid. STRIKE: the lights on the screen are the
   Grid's own, so they should move together. Turn a knob on the Grid and the
   screen's ring follows; drag one on the screen and the sound follows.
4. L for the four looks, 1 2 3 for the views, F for full screen.
5. Drop a sound file on a strip of tape.

**If the Grid stalls, or a module goes dead and comes back**, the log has
what happened. In Terminal:

    tail -n 120 ~/Library/Logs/EchoT8pe/EchoT8pe.log

The first lines after "EchoT8pe 0.7" name every MIDI port the Mac has and the
one that was opened; the "Grid, per second:" lines count what passed; the
"hands:" lines are the modules coming and going. Those are what I need.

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
   HELLO lines, then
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

Checked here, on Linux, with g++ 13 (the engine, the tools and the app also
build with clang 18):

- `canyon-tests`, 543 checks. The engine (silent until STRIKE; identical runs
  identical to the sample; never past -1 dBFS under a storm of every control;
  takes, backwards takes, silent rewind; STRIKE, CHOKE, mute; levelling; the
  screen told the truth), the Grid host against six imagined modules through
  a whole evening, the hold on PULSE, clock out and clock in, the lights of
  v0.4 (what a module is told and when, late timers, a slow card), v0.5's
  scales, chords, RISE and FALL and the body taken out at the bottom of RING,
  a tape laid on from a file while Canyon plays, and, new in v0.7, the wire
  when it is not clean: frames that come out of order or twice get nobody
  refused and nothing done twice; a module is asked to say HELLO again once
  a second at most and welcomed once for three HELLOs in a breath; two
  modules that really are on one profile are still found, whether their
  counts are far apart or close.
- Every score in `scores/` renders byte for byte what it did before the app:
  seven as v0.3.1 rendered them, and `screen.txt`, rewritten for v0.5's
  controls, as v0.5 did. The app changed nothing in the sound.
- `canyon-apptests`, 56 checks: the recorder, sample files of every kind,
  which file goes to which voice, the last session set aside, and the whole
  clock chain between two Canyons on two simulated sound cards.
- `canyon --self-test`, 186 checks: the Grid host and the map against an
  imagined Grid.
- `grid/tests`, 49 tests: the six profile files as they are loaded, their Lua
  run in a stand-in for the Grid's runtime, against the real host and engine.
  New in v0.7: hands busy on every module while every frame is heard twice,
  while every third is heard late, and a cold start with both; all six stay
  in, and a detent heard twice is taken once. (The same three tests against
  v0.6's host: modules refused as "the same profile is on two modules", and
  on the cold start none of the six gets in.)
- **The app's own checks** (`./build_app.sh check`, 76 of them), on a virtual
  display with a software renderer and no sound card: the stage draws; the
  case's margin is the same on all four sides and the modules stand evenly
  apart; every control is found under the pointer where it is drawn, in each
  view, and the three views are three; a hand on the screen turns a knob,
  steps a stepped one, puts a fader where it is dragged, presses STRIKE, RISE
  and FALL, and mutes a voice with a click; a set of three files is laid on
  while it plays, on the right voices; a file dropped on a voice's strip, and
  two dropped on a knob, go where they should, and one dropped nowhere goes
  nowhere; the tapes are saved as a set of eight files; a low, a middle and a
  high tone show red, green and blue, in all four looks, and pink noise near
  white; the name plate is at the left of the case's front and the name is
  read on it in all four looks and from the hero's corner, with nothing
  lettered beside it; a mute, a chord and a strike done by hand go to the
  log and leave the foot of the window empty; an imagined module comes in on
  the right profile (in the log, counted, not at the foot) and one on a
  profile of another revision is refused and said at the foot; of a list of
  MIDI ports with a module on a cable and a twin of the Grid both in it, the
  module on the cable is the one chosen; the session is written at quit.
  Run with g++ and with clang; and once under g++'s address and
  undefined-behaviour sanitizers, which found nothing in the app's code (the
  one leak of 640 bytes inside JUCE's Linux OpenGL set-up, as before).
- The app started as a player starts it, twice (this machine has no sound
  card, so it stood still): it came back in the look and view it was left in,
  and "Start afresh next time" set the session aside.

On the real rig:

- 10 December 2026 (v0.1 and v0.2, factory profile): it built on the Mac,
  heard the Grid, mapped it and played; moving the USB cable to another
  module, and a power cycle, each broke it in the ways described above.
- 11 December 2026: the command-line Canyon played on the Mac with its own
  six profiles on the Grid, and v0.4's lights were reported right.
- 11 December 2026, the app (v0.6): it built and ran on the Mac and "mostly
  works". The Grid did not: it would work for a bit, stall, and work again,
  with blue lights, "hands: ..." lines at the foot of the window that
  followed the controls more closely than the sound did, and `#stdoFull`
  from both EN16s in the Grid Editor's debugger; the same with the Editor
  shut. The command-line Canyon on the same Grid was snappy. v0.7 is the
  answer to that, and **v0.7 has not yet been run on the Mac.**

Not checked, and I cannot check from here:

- **Whether v0.7 cures the stalls on the real Grid.** What v0.6's host did
  with doubled and late frames is reproduced here and is gone; that this was
  what happened on the Mac is an inference from the symptoms, not something
  seen. If it still stalls, the log says why.
- **The app's sound, permissions and full screen on the Mac** beyond "mostly
  works": the Babyface chosen by itself, files dropped on the window, the
  name plate as macOS's OpenGL draws it.
- **v0.5 on the real Grid** (the scales, RISE and FALL, the bottom of RING):
  not yet reported.
- **Real MIDI ports for the clock.** It was proved against simulated time,
  not against an OXI.
- How any of it sounds. I can measure a render but not hear it.

## Not in it yet

More than one input, stereo takes, fine-resolution reads of fast scrubs,
MIDI Song Position (a follower joins on the beat, not at a bar number),
recording in anything but 24-bit WAV, MIDI clock in the app, loading samples
while the command-line Canyon runs (the app does), and feeding a body's ring
back into its loop (it howled on paper; it wants ears). Tapes from a session
are never freed until you quit: about 0.4 MB a take.

## Files

    engine/    the instrument (C++17, no dependencies)
    app/       the command-line Canyon: sound card and MIDI (miniaudio, RtMidi); the Grid host (GridHost.h); the
               screen (Screen.h serves screen.html); the recorder, sounds from a folder, the clocks
    Source/    the app (JUCE 8): Main.cpp (window, menus, what is remembered, its checks), Desk (the six modules,
               the print, the hand), Player.h (the engine on JUCE's sound and MIDI), Sound (sets), and SF-000's
               3D stage, taken over at its build 153 (Stage, Parts; what was changed is noted at the top of each)
    assets/    the stage's sheet of wear, Barlow Condensed and (for the name plate, as SF-000's badge) Barlow Semi
               Condensed (SIL Open Font License, beside them)
    CMakeLists.txt, build_app.sh   build the app; build.sh and build_tools.sh build everything else, as before
    grid/      Canyon's own Grid profiles, what makes them, and their tests (README.md there)
    tools/     offline renderer, tests, analysis scripts
    scores/    written performances
    docs/      DESIGN.md: how it works and why, and what three critics changed
    third_party/  miniaudio 0.11.22 (public domain or MIT-0), RtMidi 6.0.0 (MIT-style); licences beside them
