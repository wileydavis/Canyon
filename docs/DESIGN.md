# Canyon: how it works, and why

## The law

Everything is an echo. One part, the tape loop, is used at three speeds: slow
enough to count (rhythm), too fast to count (pitch), many at once (a room).
One clock runs it all: the pulse is the capstan, so tempo is tuning.

## One voice

    tape strip -> echo loop -> body -> gate on PRESENCE -> levelling -> bus
       (source)    (TIME,       (RING)
                    RETURN)

- **Tape strip.** Two seconds at full fidelity, held in the position domain:
  sample index is a place on the tape, not a moment. A slow recording pass
  squeezes more time into the same places, so the top end goes; that law falls
  out of the data structure. Each stretch of tape remembers the speed and the
  tempo it was written at, and plays back at that speed scaled by the pulse.
- **Echo loop.** A delay line with a tape stage (pre-emphasis, tanh,
  de-emphasis) at its input, a one-pole low-pass whose corner falls as the
  loop gets longer (6 kHz at a sixteenth, about 2 kHz at a bar), and a leveller
  on what comes back. What returns is heard at the same gain it is fed back
  at, and new sound enters scaled by sqrt(1 - g^2): total echo energy is the
  same at any RETURN, and at g = 1 nothing new enters, which is a hold.
- **Body.** Struck voices (GROUND, KNOCK, SNAP, DUST) and HAZE ring in modes:
  rotating two-number resonators whose pitch can be swept without changing
  their amplitude. Sung voices (DEEP, BED, LINE) are loops at pitch rate:
  delay lines with a damping filter, tuned with the filter's lag subtracted.
  Echoes go through the body, so every repeat is in tune and LINE can take a
  new chord tone on each one.
- **Gate.** A low-pass after the body. It rests where PRESENCE holds it and
  each strike or echo opens it by its own level, falling an octave for every
  6 dB as the event dies.
- **Levelling.** When a tape is committed it is played once, offline, through
  a copy of its own voice, and given whatever gain puts the result at that
  voice's level: a peak ceiling and a K-weighted loudness, whichever binds,
  up to +24 dB. After the body a slow 3:1 leveller rides what the alignment of
  echoes and ring does to the level.

## The voices

| Voice | Body | Register | Ring | Bus |
|---|---|---|---|---|
| GROUND | 2 modes (1, 2), swept at each strike, driven lopsidedly after the body | root or fifth, whichever is in 43 to 64 Hz | 0.2 to 0.7 s | drums |
| KNOCK | 5 membrane modes (1, 1.593, 2.136, 2.296, 2.653) | 150 to 300 Hz, root on strong beats, fifth on weak | 0.12 to 0.5 s | drums |
| SNAP | 2 shells and 4 wide formants (1.1, 1.8, 2.9, 4.6 kHz); three heads 0, 9, 19 ms | 230 to 460 Hz | 0.04 to 0.4 s | drums |
| DUST | 6 partials, each a pair 0.7% apart | fixed, 4.1 kHz | 25 ms to 0.9 s | drums |
| DEEP | 1 loop, damped at 560 Hz, gently driven | 62 to 124 Hz | 0.3 to 4 s | music |
| BED | 4 loops: root, fifth, seventh (or octave), colour an octave up; strummed 15 ms apart | root 190 to 380 Hz | 2 to 30 s | music |
| LINE | 4 loops taken in turn; each echo climbs one chord tone | 380 to 760 Hz and up two octaves | 0.4 to 6 s | music |
| HAZE | each chord tone twice, a cent apart left and right, with a 2.76 partial | 1 to 2.6 kHz | 3 to 20 s | music |

Registers are fixed windows: tempo and ROOT move pitch class only, and a
voice changes octave at a strike, never in the middle of a note. The kick's
echoes are its click and never its sub. Sung bodies also breathe on a running
hiss at -78 dBFS, so a long ring is never frozen.

## Time

- Ticks are sixteenths. Levels of the bar: cycle, 4 bars, 2 bars, 1 bar, half,
  beat, eighth, sixteenth. WHEN puts a voice on one level, on it or half way
  between. ENERGY is the deepest level allowed; a voice asked for a deeper one
  folds onto the allowed one, and newly allowed strikes fade in.
- Ticks are scheduled one sixteenth ahead of the sound, so a soft strike can
  start early and still land on the grid, and the kick can damp its own tail
  3 ms before each blow and start its duck 5 ms before.
- RETURN is reach. For a voice whose strikes are `gap` sixteenths apart and
  whose loop is `loop` sixteenths long, the loop gain is
  10^(-A/20 * loop/gap), where A is the dB lost per gap: 20 at 60% of the
  knob, 0 at 80%, and up to 6 dB of growth above. MEMORY scales A. So ENERGY
  re-derives every echo's length as it moves.
- GEAR sets one speed ratio; a voice follows it only once the ratio reaches
  that voice's threshold (highs first, GROUND last). A loop faster than 20 Hz
  is a note: it is folded into its voice's register on the nearest chord tone.

## The desk

Kick duck from the strike trigger (release 0.22 beat; -18 dB on DEEP and the
rumble, -6 on the sung voices, -3 on hats, -8 on the room). Rumble: the kick a
sixteenth later, low-passed at 1.8 times its pitch, driven, far below it.
Room: 16 delay lines mixed by a Hadamard matrix, four of them moving,
pre-delay a 64th note, sends scaled so a bigger room is not a louder one.
Drums go through a tape stage and a soft clipper; everything with a chord in
it stays clean, so saturation never adds notes that are not in the chord.
Then WEIGHT (a resonant high-pass just under the kick's pitch: the head bump),
LIGHT, mono below 150 Hz, a 2:1 glue compressor that does not listen below
100 Hz, and a look-ahead limiter at -1 dBFS.

## Tape physics, control by control

| Tape machine | Control |
|---|---|
| capstan | PULSE |
| speed selector | GEAR |
| loop length | TIME |
| what comes back off the play head | RETURN |
| print-through | TENSION |
| transport inertia | TOUCH |
| a lopsided capstan | FEEL |
| motors disagreeing | DRIFT |
| head bump | WEIGHT |
| head contact | PRESENCE |
| more play heads | SPACE |
| how hard it hits the tape | HEAT |
| lifters | CHOKE |
| splice and rewind | KEEP, BACK |

## What three critics changed

Three independent reviews of the first spec were run before the engine was
locked: one for hands and performance flow, one for sound, one for range
against pleasingness. The main things each changed:

**Hands.** Arming is a half-second hold, so a press made while turning WHEN
cannot put a strip into record; the armed voice goes silent as the tell;
pulling the fader back is a silent rewind; after a take the strip plays from
the take's start and the fader is detached until parked there; the first pass
of an arming replaces and later ones layer (MEMORY no longer decides that);
PRESENCE press is a mute; KEEP is a hold and TRAIL can be turned while holding
to choose the place; a second BACK undoes the first; STRIKE renames the
nearest beat instead of moving the grid, and out of a CHOKE it is the drop;
nothing sounds before the first STRIKE; seven places on TRAIL so noon is one;
wide flat middles on WEIGHT, LIGHT, TOUCH and GEAR; hand controls are followed
at the pace of the hand, so a slam is instant and a slow build does not step;
stepped knobs move one place per message however hard they are spun; takes
and kept places are written to disk as they happen and picked up on relaunch.

**Sound.** The kick has a two-stage sweep on amplitude-stable resonators, a
damped tail before each strike, and its own drive after the body; sung voices
became loops at pitch rate with twenty harmonics instead of a few sine-like
modes; PRESENCE became a gate that strikes open; all body tunings share one
wow and flutter, so the ratios stay pure while the pitch breathes; voices sit
in fixed registers; the room went from 8 lines to 16; the duck is keyed from
the trigger; drums and pitched voices have separate buses; SNAP and DUST got
formants, flam heads and twin partials so they do not ping like a woodblock.

**Range.** RETURN became reach, which is what lets ENERGY travel from dense
to sparse without smear at one end or dead air at the other; takes are
levelled through the body they land in; loops hold instead of clipping, and
share one budget when many are asked to hold; the lows hold only if WEIGHT is
up; TENSION leans tones apart at tempo rates instead of by cents, withholds
lows with a shelf instead of the sweep, and latches in its top tenth; GEAR
reaches voices by register; fives were added to the TIME ladder; SPACE adds
uneven play heads; strike strength and LINE's tone follow the level of the
bar; the default world puts one voice on each level.

## Suggested and not built

- Feeding a share of the body's ring back into the echo loop, so tails repeat
  and degrade. On paper the loop gain through a long ring passes one; it needs
  listening before it is trusted.
- A budget on the sub under the kick at slow tempos, and relaxing the room's
  high-pass further in passages with no kick.
- Octave-level copies of each tape for alias-free fast scrubbing.
- Pre-rolling soft strikes by more than one sixteenth.
- A park posture that matches the boot defaults exactly, and lights.

## The screen (v0.2)

Asked for on the first morning with the hardware: "a screen interface that
shows me what the settings are ... the goal is to not need it eventually."
So it is scaffolding, and built to come away cleanly.

- **It cannot touch.** The audio thread fills one small plain struct (`Shown`,
  in `Engine.h`) about sixty times a second and drops it in a lock-free queue;
  if nobody collects, it is dropped. Nothing flows the other way. The engine's
  tests still give sample-identical output with the feed running.
- **It says what the instrument says.** All wording is made in `app/Screen.h`
  from the same tables the engine plays from (`whenPos`, `timeSticky`,
  `gearSticky`, `energyCeiling`, the chord and root tables), so the page
  cannot drift from the sound. The page itself only draws.
- **It owns up to what a screenless instrument hides.** Three things that are
  invisible on the Grid are the three it makes loudest: a fader or pot whose
  position is not yet known (dashed), a tape fader that is loose after a take
  (the ring to bring it to), and what BACK would throw away (counted, and it
  counts an unkept take).
- **Same shape as the desk.** Six modules in their places, voices as columns,
  so that what the eye learns is where the hand already is.
- Served on the loopback address only, read-only, on port 7373.

The feed is also where the Grid's lights come from (v0.3): one collector
(`app/Feed.h`), two readers.

## The Grid, spoken to directly (v0.3)

The first day on the real rig found four things wrong with reading the
factory profile's plain MIDI, and none of them was about the instrument: the
numbers depend on the page; they depend on which module the cable is in; the
knobs are counters that begin again at zero with every power cycle, so they
can only be turned up; and a fader says nothing until it is moved. Each breaks
the one promise a screenless instrument has to keep, that the desk is the
state. The cure for all four is the one SF-000 already has: a small program on
each module that says who it is, where it stands, and how far it was turned.

- **Canyon's own, on SF-000's wire.** SF-000's profiles were changing under
  it the day this was built, and will again. So Canyon's are a fork (the
  helper at its revision 5), with an identity of its own in every frame. The
  handshake, the heartbeat, the pacing and the reception are untouched,
  because those are the parts that have run on the rig. Different pages,
  different identities: neither instrument hears the other, and the side
  button chooses between them.
- **Where things stand.** A module that comes in says where its faders and
  pots are. The first time, that is their value. After that the hand's last
  word stands: a fader that comes back somewhere else (it was SF-000's mixer
  for a while) waits to be brought back, and its light says which way.
  Without this, stepping back to Canyon's page would re-cue eight tapes to
  wherever a mix left the faders.
- **The TAPE faders are not paced.** Everything else sends at most one frame
  every 40 ms, which is SF-000's hard-won rule. A take is drawn from the
  moment the fader crossed each step, and 40 ms of smear on those moments put
  3 to 8 percent of wobble on the tape's speed in simulation (`printTape`'s
  own path estimate, an uneven hand), against under 2 from a message a step.
  So those eight send each step as a plain controller, three bytes, which is
  what the factory profile has always done on this rig.
- **Lights say what the desk cannot.** A light is a setting's brightness
  unless something is hidden: a voice with no place in the bar is dark, a
  muted one is drained of colour, a strip in record is red, a waiting fader
  is blue and ramps the way to go, and a TAPE light reads the strip under the
  head, so the attacks on a tape can be found by sliding its fader. STRIKE
  carries the beat, because before the first strike, under a CHOKE or with
  every voice muted there is no other sign that time is running.
- **A knob is its detents.** With the encoders sending turns, a ladder (WHEN,
  ROOT, SHADE, CYCLE) moves one rung for each detent felt, and a continuous
  knob moves 1/80 of its range for an unhurried detent and up to three times
  that for a hurried one, which is SF-000's law, so the same knobs feel the
  same in both instruments.
- **The host is bytes in, bytes out** (`app/GridHost.h`): no ports, no
  threads, so the same object that plays is the one the tests drive, against
  six imagined modules (`app/GridCheck.h`, also `canyon --self-test`) and
  against the real helper in a stand-in for the Grid's runtime (`grid/tests`).

## The session on tape, clocks, and sounds from a folder (v0.3)

- **Recording is the app's, the gesture is the instrument's.** Holding PULSE
  (half a second, like every other hold) asks; the app starts or stops a
  writer thread; the audio thread only drops samples in a ring. The file is
  made true every two seconds and split well short of what a WAV can hold,
  because the sets it is for are hours long. PULSE's light is red while it
  runs: red is only ever record.
- **A clock is the sound's, or it drifts.** Ticks are not made by a timer. The
  engine says at which of its own samples each falls, and a thread sends each
  at the moment that sample is heard, through a map between the computer's
  clock and the sound card's (a delay-locked loop on when buffers are asked
  for). Start goes with the first STRIKE, and again with a STRIKE out of a
  CHOKE, because that is when Canyon's time begins.
- **Following is a loop, not a relay.** Arriving ticks jitter by a millisecond
  or so. The engine believes the first few outright (the second gives the
  tempo exactly) and then lets each only nudge a second-order loop, and lays
  its sixteenths out from the loop's belief, anticipated by the sound card's
  latency so that Canyon is heard with the other machine and not behind it.
  The other machine's Start is the one. Its Stop stops the strikes and lets
  the loops ring. The hands still win: a STRIKE starts Canyon at any time,
  on the other machine's own sixteenth nearest the finger.
- **Tempo is tuning, so a followed tempo is too.** Tape speed and the root
  follow the clock, smoothed as PULSE's own changes are.
- **A fresh start never writes over the last session.** `--default` and
  `--samples` move its files into a folder of their own first.
- **A sample is a take made with a steady hand.** Two seconds at full
  quality; longer is laid on slower and loses top, as a slow pass does; past
  eight seconds the rest is left off, where the tape's own limit (eighty)
  would have given mud.

## What is not kept rides along (v0.3.1)

Found while writing the manual, by asking the engine instead of the README.

- **A take is wander, like a turned knob.** In v0.3 the trail compared the
  tape it wanted with the tape on the strip, so any TRAIL message put the
  kept tape back, and a take that had not been kept was gone: a pot that
  flickers by one step was enough. Now each strip remembers the tape the
  trail last asked it for (`baseTape_`, as `base_` is for the knobs), and
  follows only when the trail asks for a different one. That is the rule a
  stepped knob already had. A take stays until BACK drops it, BACK again
  restores it, or the trail reaches a world with its own tape for that voice.
- **A restart is where you stopped.** The session file always held TRAIL's
  position and nothing read it. Now the trail is put back where it was, with
  the session's knobs and tapes over it as wander, so BACK means after a
  restart what it meant before. It mattered more in v0.3 than in v0.2: the
  profiles read every pot at start, so TRAIL was applied at once, to the
  wrong base, and the wander was thrown away. A pot found somewhere else is
  walked to, as a hand would have walked it.
- **The same sound is the same tape.** Every kept world and the session are
  files of their own, so one unrecorded strip came back from disk as several
  tapes, and BACK offered to drop eight tapes after every restart. Tapes
  with the same samples are made one again when they are read.

## The lights that keep time (v0.4)

Asked for after a first night on the real Grid: red for how things stand,
amber for what is chosen, green for movement; a picture of the beat for the
voice in hand; and a sweep that matches what is heard. Three decisions.

**Where the picture goes.** The EN16s. The player does not read their sixteen
lights for settings (a knob's setting is found by ear), and sixteen lights in
four rows is a bar in four beats without any explaining. The faders' lights
keep their jobs, since a fader's place is already in the hand. Each side's
EN16 shows the voice last touched on that side; that voice's WHEN turns amber
so the eye can find whose bar it is. A fader trembling between two steps is
not a touch (it has to move two).

**Who steps the lights.** The modules. A frame for every sixteenth, sent when
the sixteenth is due, would arrive late by whatever the wire and the module
take and by up to a 5 ms service; and four frames a beat to five modules is
traffic the rig has already shown it dislikes. So a module is told once a
beat where the bar is (CLOCK: the next sixteenth, how long until it is
*heard*, a sixteenth's length and the swing, in 64ths of a millisecond) and
runs its System timer a sixteenth at a time from there. What it lights comes
separately and only when it changes: GRID for an EN16's bar, STEPS for the
sixteenths a WHEN or STRIKE flashes on. Both carry two bars, of even and odd
number, so a bar that differs from the one before is already on the module
when its one arrives; the host leaves the old bar's slot alone for the first
sixteenth of the new one, in case the module has not crossed the line yet.

A module's timer is not exact and each step is timed from the one before, so
lateness adds up between tellings. Two things bound it. The host tells a
module only of the sixteenth it is already waiting for, and only while 30 ms
remain (told later, it would be handed the one after and the one it was
waiting for would never show). And a module that is told of the next
sixteenth while still waiting to show the one before shows that one at once.
With timers 3 ms late every time the pass is never more than 9 ms behind and
never skips; the same holds in the stand-in runtime with a 7 ms clock.

**What "heard" means.** The engine's picture of itself now carries the sample
it was true at and the length of a sixteenth, so any sixteenth's sample is
known. The app turns that into the moment it is heard: the time map (the
same one the MIDI clock uses) says when the sound card took that sample, and
the card's buffer is added. What Canyon cannot know is how long a frame takes
to cross USB and the Grid to a module, or what the card adds beyond its
buffer: `--light-offset` is for the sum of those, found by ear once.

What the lights say will strike is worked out by the scheduler's own rule
(WHEN under ENERGY's ceiling, offbeat voices sharing a tick they were folded
onto, the rung of ghosts) from the same tables, and held against what the
engine does strike, sixteenth by sixteenth, across ten settings of the
instrument (`canyon --self-test`).

Frames of lights are paced: two to a service for the lights that keep time,
then one or two of the ordinary kind; a module's bar at most once in 60 ms,
so a sweep of ENERGY does not flood it.

## Chords that obey a scale, and a strip with no body (v0.5)

Asked for: ROOT to obey a scale so that moving it makes progressions; then,
since the kept worlds were never used, the walk on a button and the scale on
the pot that was TRAIL. And a voice recorded onto LINE sounded right except
for the body ringing after it.

Harmony now has four parts, each on the control suited to it. ROOT, a
clicking knob, is the key, as before (twelve pure fifths). SCALE, a pot, is
the scale built on it: its angle is the scale, seen without a light. RISE and
FALL, buttons, walk the chord up and down the scale, because a chord change
is a moment and wants a press. SHADE, a clicking knob, is how the chord on
that degree is filled in.

The seven scales are ordered so that each is one note from its neighbour
(Lydian, Ionian, Mixolydian, Dorian, Aeolian, Phrygian, then Hijaz, which is
Phrygian with its third raised), with Dorian, the symmetric one, at noon. The
pot has to pass well beyond the line between two places before the scale
changes, so a pot left near a line does not flutter between two scales.

Every voice leans on a perfect fifth above the chord's root (the kick's
choice of root or fifth, the bass, the bed's strum). So a chord stands only
on degrees whose fifth is perfect: the walk passes the one diminished degree
of each diatonic scale and Hijaz's three, leaving six chords, or four. If the
scale changes under a chord whose degree no longer stands, the chord goes to
the one below.

A chord is tuned pure against its own root, whatever the degree: thirds 5/4
or 6/5 as the scale gives them, sixths 5/3 or 8/5, a minor seventh 7/4 over a
major third or an open second, 9/5 over a minor third, 16/9 over a fourth.
Its root is the scale's own degree. So a chord's tones can sit a comma or so
from the scale's (the widest, 7/4 for a minor seventh, by up to 49 cents):
the price of every chord ringing clean in resonators that ring for seconds.
SHADE's home, bare fifths, is the same on every degree of every scale, which
is why none of this changes the sound until a chord control is touched.

RING's bottom tenth fades the body out and brings the raw tape up in its
place, whole, without the high-pass it has when it only rides beside a body.
Each voice's raw level is set so that a voice-like take is about as loud
without the body as with it (within 2 dB, more if a held note sits on one of
the body's own resonances). From a tenth up, RING is exactly what it was.

The kept worlds (TRAIL, KEEP, BACK) are switched off, not yet taken out:
`Engine::setWorlds`. Their tests still run, with them switched on.

## The app (v0.6)

The app is the same instrument with a window, not a second one. `Player.h`
owns the engine, the feed, the Grid host, the recorder and the time map
exactly as `app/Main.cpp` does, and drives them through JUCE's sound and MIDI
in place of miniaudio's and RtMidi's. Nothing in `engine/` knows it is there,
except for one door: `Engine::loadTapeNow`, which hands a tape made from a
file to the audio thread the way the worker hands over a finished take, so a
set can be laid on while it plays.

The desk is SF-000's 3D stage taken over whole (`Stage`, `Parts`, at SF-000's
build 153), and built only from the parts that stage already knows how to
draw: plates, knobs with their rings of lights, keys (a fader's cap is a key
that is never pressed), lamps, hollows (a fader's slot) and panes (a strip of
tape). So the four looks, the three views and the eye are SF-000's, to the
letter. What was changed in the copy is listed at the top of `Stage.cpp`: a
knob's size; the case's size; a setting for the outline looks' glow; eight
places, not two, that keep the colours of their print in the outline looks,
and the print alone, not the ground under it; and one mend (the first frame
of an outline look was drawn with nothing printed on it, because making that
look's own buffers left one of them bound where the sheet's print should be).

**Where things are.** The six modules sit as on the table, each 540 units
square, 14 apart, in a case 32 larger than them on all four sides; `Desk.cpp`
holds the case's size to that at compile time. Inside a module the controls
are on the module's own four-column grid. A control's name is printed in
front of it, nearer the player, because from the player's seat a knob hides
what is behind it.

**The lights** are not a second opinion. A light on the screen is what
`Host::light` says the Grid's own is told to be, and the three things a
module adds by itself as time passes (the bar on an EN16, WHEN's green on a
strike, STRIKE's beat) are worked out from the same numbers the host sends
it. In the outline looks, which have one colour, a light is filled in or it
is not: only one that stands out is.

**A tape's colour is what is on it.** Each strip is cut into 66 slices. Two
splits, each two one-pole filters in a row, divide a slice's sound into lows
(under 200 Hz), middle and highs (over 2.5 kHz), measured at the speed that
stretch of tape was recorded at, so a slow pass, which has lost its top, has
few highs to show (at a quarter speed two thirds of them, at an eighth a
quarter). The three amounts mix the Grid's own red, green and blue, the most
of the three deciding and the others only tinting it. Lows and highs are
trimmed by a fraction of a decibel so that pink noise from 20 Hz to 20 kHz,
which has as much in every octave as in the next, comes out with the three
alike: white. That is the sense in which a colour is a balance. On the day
outline the same hues are deepened until they stand on white. A tape never
changes once it is made (a take makes a new one), so each is looked at once.

**The hand.** A drag on a knob is counted from where the button went down
once it has moved three points; a click is a press let go by the desk's own
timer a moment later; a fader's cap goes to the pointer. Sounds dropped on
the window find their voice through the same question the pointer asks, with
the strip of tape counted as part of its voice.

**Its checks** (`--check`) drive the real window: the real stage on a
display, the real mouse handlers, the real engine run by hand in place of a
sound card. They never turn the message loop themselves while they wait. On
Linux, JUCE's loop loses a quit that is asked for after a callback has turned
the loop from inside itself; the first version of the checks did, and hung
at the end one run in three.

## EchoT8pe, and a wire that is not clean (v0.7)

**The name.** The app is EchoT8pe: its bundle, its window, its menus, and a
name plate on the front of its case at the left. The name plate is SF-000's
badge (the same plate, the same letters, the same white, Barlow Semi
Condensed SemiBold), which SF-000 wears on top; this case is all modules on
top, and has a front. The stage prints only on tops, so the name plate is one
new kind of surface (kind 5 in the surface shader) whose face toward the
player takes its print from a picture of its own, and the lettering is given
a little light of its own because the case's front is turned from the sun.
The instrument is still Canyon everywhere else: the engine, the profiles, the
wire, the command-line player, the session folder.

**What v0.6 did to the Grid on the Mac.** The app worked for a bit, stalled,
and worked again; "hands: ..." lines at the foot of the window followed the
controls more closely than the sound did; faders came back blue; the Grid
Editor's debugger showed `#stdoFull` from both EN16s. The command-line Canyon
on the same Grid, the same day, was snappy. So the fault was in what the app
does that the command-line Canyon does not, or in something both do that
only the app's circumstances set off. Read side by side, three differences:

1. The app opened every MIDI input with "Grid" or "Intech" in its name; the
   command-line Canyon opens one. Two inputs that carry the same modules
   hand every frame over twice.
2. The app's Grid thread, its window and its timer all wrote control events
   into the engine's queue, which takes one writer; the command-line Canyon
   puts a lock round its writers.
3. The host's remarks were handed to the window from the Grid's own threads.

And one thing in the host itself, which both programs share. A frame whose
number was not ahead of the last one taken (it came twice, or it came after
the frame that followed it) was counted against its module, and four in six
seconds were taken for a second module on the same profile: REJECT, three
seconds of refusals, the module's lights blinking red, then HELLO again, and
any fader that had moved meanwhile waiting in blue pickup. SF-000's host,
which the same Grid has never upset, simply leaves such frames out. On a
clean wire the count never rises. With two inputs open every frame is a
repeat. And on a busy Grid a frame can be dropped on the shortest way round
(a module that cannot pass a message on flashes blue and drops it) and
arrive by a longer one, after its successor: then a hand busy on a control is
what sets the count off, which is what was seen. Run against v0.6's host with
the profiles' own Lua, a wire that hands frames over twice gets every module
refused as "the same profile is on two modules", and a cold start on it lets
none of the six in (`grid/tests`, the three rough-wire tests).

**What the host does now.**

- A late or repeated frame is left out and nothing is held against the
  module. It is counted, for the log.
- Two modules really on one profile are still found, by their heartbeats
  alone. The second counts for itself, so its heartbeats carry another
  count's numbers: far behind this one's, or numbers this one has already
  used. A heartbeat that is only late carries a number that was passed over,
  just behind; an echo is the same number and bytes a moment after the
  original. Neither counts. Six that do, in six seconds, and both are
  refused as before. (Two welcomed by the very same WELCOME and never
  touched count in step and are not told apart by this; they are told apart
  when they say HELLO, from two places.)
- OBSERVE and READY are taken whenever they come, once: a module answers its
  WELCOME with both at once, and its next frame can overtake them.
- A module that beats in the session it was welcomed to but never came in
  ready has lost its READY on the way: it is taken in if its OBSERVE came,
  and asked to begin again if not. Before, it sat there beating for ever.
- A module beating in a session Canyon does not know is asked to say HELLO
  again once, and again only most of a second later, not at every beat. A
  HELLO that comes within 0.3 s of that module's WELCOME, before it is ready,
  is not answered with another. A module's output holds about five frames
  (255 characters); asked or welcomed in a run it overruns, which the
  debugger shows as `#stdoFull`.

**What the app does now.** One input, chosen as the command-line Canyon
chooses it, preferring a name that is there in both directions (a module on
a cable) over one that is not (a twin of the Grid, whose two ports are named
for their directions). A Grid plugged in or pulled is noticed by whether the
port it has is still there, not by counting ports. The host's remarks are
kept under a lock and read out by the timer. Writers to the engine take
turns. Nothing a hand brings about is shown at the foot of the window: it is
written to a log, with a line every ten seconds, when anything is amiss, that
counts what went each way by kind and what the wire did to it.

**What is not known.** That doubled or late frames are what happened on the
Mac is inferred from the symptoms and from reproducing them here; nothing was
measured there. If the stalls remain, the log's port list and counts are the
next evidence. The TAPE faders still send every step as a plain controller,
which is the pattern that overran this same Grid under SF-000's revision 2
(a pot that sent a frame for every step); the command-line Canyon has played
with them so, but if the count of them in the log is what coincides with the
trouble, they will have to be paced, in a new revision of the profiles.

## Open questions for hardware

Whether a helper file may send plain MIDI (the TAPE faders depend on it, and
fall back to frames if not). How exact a module's timer is and how long a
frame takes to reach it (the pass, `--light-offset`). Whether red, amber,
green and blue read apart on the modules' LEDs at these brightnesses
(`--look`). How the
detent law feels on TIME and RETURN. What the sound card adds beyond its
buffers (`--clock-offset`). Whether 16 ms per fader step is fine enough for
scrubbing. Whether GEAR belongs under "body".
