-- Canyon's Grid helper, protocol 1, profile revision 5. One file for all six modules; the System Setup of each
-- profile says which module it is, its instance and its hash. Forked from SF-000's helper (controllers/grid/lua/
-- sf000.lua, its revision 5) with the handshake, the pacing and the reception left exactly as they run on the rig.
-- (profile revision 5: no control's value register is ever written; see paint)
-- Canyon's own: the SysEx identity (7D 43 59, so neither instrument hears the other's page), the eight TAPE faders,
-- which send every step as a plain controller, and the lights, which since revision 2 keep time by themselves: the
-- module is told the tempo and where the bar is, and steps its own lights, so the pass lands when the step is heard.
-- make.py takes the comment lines out of the copy inside each profile; what is loaded must stay under 15 KB.
-- Page files are uploaded verbatim: Editor translates human API names only in event blocks, so the firmware's
-- compact names are bound here, with the human names as the fallback a stand-in runtime uses.
local element = ele or element
local led_color = glc or led_color
local led_value = glp or led_value
local led_timeout = glt or led_timeout
local led_animation_phase_rate_type = glpfs or led_animation_phase_rate_type
local midi_sysex_send = gmss or midi_sysex_send
local midi_send = gms or midi_send
local page_current = gpc or page_current
local module_rotation = gmr or module_rotation
local module_position_x = gmx or module_position_x
local module_position_y = gmy or module_position_y
local timer_start = gtt or timer_start
local set_rx_mode = grxm or rx_mode
local function ledIndex(e) return (e.lix or e.led_index)(e) end
local function elementIndex(e) return (e.ind or e.element_index)(e) end
local function encoderValue(e) return (e.eva or e.encoder_value)(e) end
local function buttonValue(e) return (e.bva or e.button_value)(e) end
local function potValue(e, ...) return (e.pva or e.potmeter_value)(e, ...) end
local function potState(e) return (e.pst or e.potmeter_state)(e) end
local M = {}
local VER = 1
local HELLO, OBSERVE, READY, INPUT, BEAT = 1, 2, 3, 4, 5
local WELCOME, REJECT, FEEDBACK, ACK, RESYNC = 65, 66, 67, 68, 69
local CLOCK, STEPS, GRID, LOOK = 70, 71, 72, 73
local LAYER = 1
local SILENT = 8         -- ticks (of 500 ms) with nothing from Canyon: it has gone
local PULSE = 100        -- LED ticks a pulse runs before the next tick renews it
local GAP = 20           -- ms: a pot, an encoder or a fader that is not a TAPE sends at most one INPUT a GAP; what comes
                         -- meanwhile goes at its end (its newest place; an encoder's turns summed). A frame for every step
                         -- filled the module's output and the USB link on the rig, and the heartbeats were lost with the rest.
                         -- (40 until revision 3: the hand was heard up to 40 ms late in a fast move. 20 is at most fifty
                         -- frames a second for a control, where a frame a step was several hundred.)
-- The eight TAPE faders (left and right EF44) are the exception: a take is drawn from the moment the fader crossed each
-- step, and a frame a GAP smears those moments by up to 40 ms. Each step goes at once as a plain controller, three
-- bytes, as the factory profile sends it: channel 11 (10 counting from 0), numbers 102 to 109, GROUND to HAZE.
local TAPE_CH, TAPE_CC = 10, 102
-- (Revision 4: the TAPE faders send numbered INPUT frames like every other control, at most one every TAPE_GAP ms. A
-- plain controller carries no number, so one that came late, or twice, by another way round the modules was taken
-- for where the fader is: the fader jumped back and the head with it. A frame that comes late is now left out.
-- TAPE_GAP is short enough that a take keeps the hand's timing; the engine glides between frames.)
local TAPE_GAP = 6
-- The lights: red is how things stand, amber is what is chosen or will strike, green is a strike landing now, and
-- blue is something waiting on the hand (a fader to bring back, a muted voice, a BACK that can be undone).
local RED, AMBER, GREEN = {255, 0, 0}, {255, 96, 0}, {0, 255, 0}
-- how bright (0..127): a step at rest, the pass, a step that strikes, one that half strikes, a strike landing.
-- Canyon sends its own (LOOK), so these are tuned from its command line and not by loading profiles again.
local LK = {5, 45, 70, 16, 110}
-- state -> r, g, b, pattern (0 steady, 1 slow pulse, 2 fast blink, 3 ramp up, 4 ramp down, 5 blink)
local PAL = {
  [0] = {0, 0, 0, 0},                           -- OFF
  [1] = {255, 0, 0, 0},                         -- LEVEL: red, as bright as its level
  [2] = {255, 0, 0, 1},                         -- WAIT
  [3] = {255, 0, 0, 0},                         -- FULL
  [4] = {0, 80, 255, 3},                        -- PICKUP UP: bring it up
  [5] = {0, 80, 255, 4},                        -- PICKUP DOWN: bring it down
  [6] = {0, 20, 64, 0},                         -- MUTED: waiting to be let back in
  [7] = {0, 80, 255, 0},                        -- UNDO: BACK again puts it back
  [8] = {255, 0, 0, 5},                         -- ARMED (and the session on tape): blinking
  [9] = {255, 0, 0, 0},                         -- TAKING
  [10] = {255, 96, 0, 2},                       -- READY: let go now
  [11] = {255, 96, 0, 0},                       -- SELECTED: amber, as bright as its level
  [13] = {255, 0, 0, 2},                        -- FAULT (and any state this helper does not know)
  [15] = {40, 0, 0, 1},                         -- NO HOST: Canyon's page, and Canyon is not running
}
local FAULT, NOHOST = 13, 15
local S

-- what each element is: 'e' encoder (with its press), 'f' fader, 'p' pot, 'b' button
local KINDS = {[0] = "eeeeffff", "eeeeeeeeeeeeeeee", "ppppffffbbbb"}

local function kind(e) return S.kinds:sub(e + 1, e + 1) end
local function sevens(v, n)
  local t = {}
  for i = 1, n do t[i] = (v >> (7 * (i - 1))) & 127 end
  return t
end

local function send(op, p)
  S.seq = (S.seq + 1) & 16383
  local f = {240, 125, 67, 89, VER, op, S.role, S.ses & 127, (S.ses >> 7) & 127, (S.ses >> 14) & 127,
             S.seq & 127, (S.seq >> 7) & 127, #p}
  for i = 1, #p do f[#f + 1] = p[i] end
  local c = 0
  for i = 5, #f do c = c + f[i] end
  f[#f + 1] = c & 127
  f[#f + 1] = 247
  midi_sysex_send(table.unpack(f))
end

local function clamp7(v) if v < 0 then return 0 elseif v > 127 then return 127 end return v end
local function three(p, i) return p[i] | (p[i + 1] << 7) | (p[i + 2] << 14) end

local function hello()
  local p = sevens(S.inst, 5)
  p[6] = S.rev
  local h = sevens(S.hash, 4)
  for i = 1, 4 do p[6 + i] = h[i] end
  p[11] = S.mod
  p[12] = page_current()
  p[13] = module_rotation() & 3                  -- (4 until revision 4: its TAPE faders spoke plain controllers)
  p[14] = clamp7(module_position_x() + 64)
  p[15] = clamp7(module_position_y() + 64)
  send(HELLO, p)
end

-- Paint one element. (Until revision 5 a fader's or pot's light level was also written into its value register, as
-- SF-000 writes its target there. On the hardware that register is what the next move reads and what a move is
-- measured against: a light changing while the hand moved sent the light's level as the fader's place, and a fader
-- whose register held its light's level did not report reaching that place. A TAPE light reads the tape under the
-- head and changes all the time, so TAPE faders jumped toward the bottom and back, and stopped short of the end.
-- Nothing here writes a control's value now.)
local function paint(e, st, lv)
  local c = PAL[st] or PAL[FAULT]
  S.lv[e], S.fon[e] = lv, nil
  S.was[e] = st
  if c[4] ~= 0 and S.led[e] == st then return end   -- a pattern already running is not begun again
  local a = ledIndex(element[e])
  led_color(a, LAYER, c[1], c[2], c[3])
  local pat = c[4]
  if pat == 0 then
    local v = 255
    if st == 1 or st == 11 then v = lv * 2 end
    led_animation_phase_rate_type(a, LAYER, v, 0, 0)
    led_timeout(a, LAYER, 0)
    S.anim[e] = nil
  else
    local rate, shape = 2, 3
    if pat == 2 then rate, shape = 8, 2 elseif pat == 3 then rate, shape = 4, 0 elseif pat == 4 then rate, shape = 4, 1
    elseif pat == 5 then rate, shape = 4, 2 end
    led_animation_phase_rate_type(a, LAYER, 0, rate, shape)
    led_timeout(a, LAYER, PULSE)
    S.anim[e] = rate
  end
  S.led[e], S.was[e] = st, st
end

local function paintAll(st)
  for e = 0, S.n - 1 do paint(e, st, 0) end
end

-- The lights that keep time. One colour, steady, at a brightness of 0..127.
local function lit(e, c, v)
  local a = ledIndex(element[e])
  led_color(a, LAYER, c[1], c[2], c[3])
  led_animation_phase_rate_type(a, LAYER, v * 2, 0, 0)
  led_timeout(a, LAYER, 0)
  S.anim[e], S.led[e] = nil, nil
end

-- An EN16 is one bar: sixteen lights, a row to a beat. S.g[parity] = {steps that strike, steps that half strike},
-- for the bars of even and of odd number: the next bar's is here before the bar line is.
local function cell(i, head)
  local g = S.g[S.dpar]
  local k = ((g[1] >> i) & 1) * 2 + ((g[2] >> i) & 1)
  if head then
    if k >= 2 then lit(i, GREEN, LK[5]) elseif k == 1 then lit(i, GREEN, LK[5] >> 1) else lit(i, RED, LK[2]) end
  elseif k >= 2 then lit(i, AMBER, LK[3])
  elseif k == 1 then lit(i, AMBER, LK[4])
  else lit(i, RED, LK[1]) end
end
local function cells()
  for i = 0, 15 do cell(i, i == S.head) end
end

-- A light that flashes as something lands: a WHEN knob green as its voice strikes, STRIKE on each beat.
local function flash(e, on, k)
  if on then
    if kind(e) == "b" then lit(e, RED, k == 0 and 127 or LK[2]) else lit(e, GREEN, LK[5]) end
    S.fon[e] = true
  elseif S.fon[e] then
    paint(e, S.was[e] or 0, S.lv[e] or 0)
  end
end

-- One sixteenth, as it is heard: step k of the bar whose parity is par.
local function step(k, par)
  if S.g then
    local was, o, n = S.head, S.g[S.dpar], S.g[par]
    S.head, S.dpar = k, par
    if o[1] ~= n[1] or o[2] ~= n[2] then cells()
    else
      if was then cell(was, false) end
      cell(k, true)
    end
  end
  local f = S.fl[par]
  if f then
    for e, m in pairs(f) do flash(e, (m >> k) & 1 == 1, k) end
  end
end

-- Time has stopped: no pass, nothing landing.
local function still()
  if S.g and S.head then S.head = nil cells() end
  for e, _ in pairs(S.fon) do flash(e, false, 0) end
end

local function lost()
  S.ses, S.admitted, S.ready = 0, false, false
  S.ck.run, S.g, S.fl, S.head, S.dpar = false, nil, {}, nil, 0
  paintAll(NOHOST)
end

-- What is where now: positions of faders and pots, and buttons held. Observation only.
local function observe()
  local p = {0}
  for e = 0, S.n - 1 do
    local k, v = kind(e), nil
    if k == "f" or k == "p" then v = potState(element[e])
    elseif S.down[e] then v = 127 end
    if v ~= nil then
      p[#p + 1] = e
      p[#p + 1] = clamp7(v)
      p[1] = p[1] + 1
    end
  end
  send(OBSERVE, p)
end

function M.init(self, role, mod, inst, rev, hash)
  S = {role = role, mod = mod, inst = inst, rev = rev, hash = hash, ses = 0, seq = 0, hseq = -1,
       admitted = false, ready = false, silent = 0, tick = 0, n = #KINDS[mod], kinds = KINDS[mod],
       down = {}, led = {}, anim = {}, rejected = 0, gap = {}, pend = {}, lv = {}, was = {}, fon = {}, fl = {},
       dpar = 0, ms = 0, ck = {run = false, k = 0, par = 0, per = 8000, sw = 0, acc = 0}}
  -- the TAPE faders: the left EF44's are GROUND to DUST, the right's DEEP to HAZE (if this firmware can send plain MIDI)
  S.tape = (role == 0 and TAPE_CC) or (role == 2 and TAPE_CC + 4) or nil
  -- Firmware counts the System element too. KINDS counts only physical controls;
  -- the System element's timer index is therefore S.n on both hardware and a stand-in.
  -- SysEx defaults off in firmware: handle host messages and forward USB to the Grid network.
  if set_rx_mode then set_rx_mode(1, 3) end
  self.sysexrx_cb = function(s, h, hex) M.rx(hex) end
  for e = 0, S.n - 1 do
    local a = ledIndex(element[e])
    for l = 0, 2 do led_color(a, l, 0, 0, 0) led_value(a, l, 0) end
  end
  paintAll(NOHOST)
  timer_start(S.n, 500)
  hello()
end

-- The System timer. While time runs it fires once a sixteenth (per and sw are in 64ths of a millisecond; sw is
-- how much later the offbeat sixteenths come, which is swing), and the slow duties are done every half second of it.
function M.tick(self)
  local ck, ms = S.ck, 500
  if ck.run and S.admitted then
    local k = ck.k
    step(k, ck.par)
    ck.k = (k + 1) & 15
    if ck.k == 0 then ck.par = 1 - ck.par end
    ck.acc = ck.acc + ck.per + ((k & 1) == 0 and ck.sw or -ck.sw)
    ms = ck.acc >> 6
    ck.acc = ck.acc & 63
    if ms < 1 then ms = 1 end
  end
  timer_start(S.n, ms)
  S.ms = S.ms + ms
  if S.ms < 500 then return end
  S.ms = 0
  S.tick = S.tick + 1
  if S.admitted then
    S.silent = S.silent + 1
    if S.silent >= SILENT then
      lost()
      hello()
    else
      send(BEAT, {page_current()})
    end
  elseif S.tick % 2 == 0 then
    hello()
  end
  for e, _ in pairs(S.anim) do led_timeout(ledIndex(element[e]), LAYER, PULSE) end
end

local function newer(seq)
  if S.hseq < 0 then return true end
  local d = (seq - S.hseq) & 16383
  return d > 0 and d < 8192
end

function M.rx(hex)
  local n = #hex // 2
  if n < 15 or n > 115 then return end
  local b = {}
  for i = 1, n do
    local v = tonumber(hex:sub(2 * i - 1, 2 * i), 16)
    if v == nil then return end
    b[i] = v
  end
  if b[1] ~= 240 or b[n] ~= 247 or b[2] ~= 125 or b[3] ~= 67 or b[4] ~= 89 or b[5] ~= VER then return end
  local len = b[13]
  if n ~= 15 + len then return end
  local c = 0
  for i = 5, 13 + len do
    if b[i] > 127 then return end
    c = c + b[i]
  end
  if (c & 127) ~= b[14 + len] then return end
  local op, role = b[6], b[7]
  if op < 64 then return end                       -- another module's own frame, heard on the network
  if role ~= S.role and role ~= 127 then return end
  local ses = b[8] | (b[9] << 7) | (b[10] << 14)
  local seq = b[11] | (b[12] << 7)
  local p = {}
  for i = 1, len do p[i] = b[13 + i] end
  if op == RESYNC then
    if S.admitted then lost() end
    hello()
    return
  end
  if op == WELCOME or op == REJECT then
    if len < 5 then return end
    local inst = 0
    for i = 1, 5 do inst = inst | (p[i] << (7 * (i - 1))) end
    if inst ~= S.inst then return end
    if op == REJECT then
      lost()
      S.rejected = p[6] or 0
      paintAll(FAULT)
      return
    end
    if ses == 0 then return end
    S.ses, S.admitted, S.ready, S.silent, S.hseq, S.rejected = ses, true, false, 0, seq, 0
    S.ck.run, S.g, S.fl, S.head, S.dpar = false, nil, {}, nil, 0
    paintAll(0)
    observe()
    send(READY, {})
    S.ready = true
    return
  end
  if not S.admitted or ses ~= S.ses or not newer(seq) then return end
  S.hseq, S.silent = seq, 0
  if op == FEEDBACK then
    local k = p[1] or 0
    if len ~= 1 + 3 * k then return end
    for i = 0, k - 1 do
      local e, st, lv = p[2 + 3 * i], p[3 + 3 * i], p[4 + 3 * i]
      if e < S.n then paint(e, st, lv) end
    end
  elseif op == CLOCK and len == 10 then
    -- p: 1 time is running, 2 the parity of the next sixteenth's bar, 4 the sixteenth before it is sounding now and
    -- must be shown (time has just begun, or been struck anew); the next sixteenth (0..15); how long until it is
    -- heard, ms; a sixteenth's length and the swing, in 64ths of a ms
    local ck, par, k = S.ck, (p[1] >> 1) & 1, p[2] & 15
    if (p[1] & 1) == 1 then
      -- (this module's own timer may be running late: if it was still waiting to show the sixteenth before, that
      -- is shown now and not passed over)
      local bk = (k - 1) & 15
      if (p[1] & 4) ~= 0 or (ck.run and ck.k == bk) then step(bk, k == 0 and 1 - par or par) end
      ck.run, ck.par, ck.k, ck.per, ck.sw, ck.acc = true, par, k, three(p, 5), three(p, 8), 0
      local d = p[3] | (p[4] << 7)
      if d < 1 then d = 1 end
      timer_start(S.n, d)
    else
      ck.run = false
      still()
      timer_start(S.n, 500)
    end
  elseif op == GRID and len == 12 then
    -- the bars of even number, then of odd: the steps that strike, the steps that half strike
    local o = S.g and S.g[S.dpar]
    S.g = {[0] = {three(p, 1), three(p, 4)}, {three(p, 7), three(p, 10)}}
    local g = S.g[S.dpar]
    if not o or o[1] ~= g[1] or o[2] ~= g[2] then cells() end
  elseif op == STEPS and len == 1 + 7 * (p[1] or 0) then
    -- for each light listed: the sixteenths it flashes on, in bars of even number and of odd
    local f = {[0] = {}, {}}
    for i = 0, p[1] - 1 do
      local e = p[2 + 7 * i]
      if e < S.n then f[0][e], f[1][e] = three(p, 3 + 7 * i), three(p, 6 + 7 * i) end
    end
    S.fl = f
  elseif op == LOOK and len >= 5 then
    for i = 1, 5 do LK[i] = p[i] end
    if len >= 6 then AMBER[2] = p[6] * 2 end
    if S.g then cells() end
  end
end

-- the controls --------------------------------------------------------------------------------
local function input(cc, v)
  if S and S.ready then send(INPUT, {S.role, cc, v & 127}) end
end

-- one INPUT a GAP for each turning or moving control; its element's own timer sends what came meanwhile
local function gapOf(e)
  if S.tape and e >= 4 and e < 8 then return TAPE_GAP end
  return GAP
end

local function soon(e, cc, v, sum)
  if not S.ready then return end                  -- (before READY nothing is sent, nor kept to send later)
  if S.gap[e] then
    S.pend[e] = {cc, v, sum}
  else
    input(cc, v)
    S.gap[e] = true
    timer_start(e, gapOf(e))
  end
end

local function flushOne(e)
  local p = S.pend[e]
  if p == nil then return false end
  S.pend[e] = nil
  input(p[1], p[2])
  return true
end

function M.flush(self)
  if not S then return end
  local e = elementIndex(self)
  if flushOne(e) then timer_start(e, gapOf(e)) else S.gap[e] = nil end
end

function M.turn(self)
  if not S then return end
  local e = elementIndex(self)
  local v = encoderValue(self)
  if v == 0 then return end
  local d = v
  if d >= 64 then d = d - 128 end
  local p = S.pend[e]
  if S.gap[e] and p ~= nil then d = d + p[3] end
  if d > 63 then d = 63 elseif d < -63 then d = -63 end
  soon(e, 20 + e, d & 127, d)
end

function M.press(self)
  if not S then return end
  local e = elementIndex(self)
  local v = buttonValue(self)
  flushOne(e)                                     -- (a turn waiting goes first: a press never overtakes it)
  S.down[e] = v > 0 or nil
  if kind(e) == "b" then input(40 + e - 8, v) else input(40 + e, v) end
end

function M.move(self)
  if not S then return end
  local e = elementIndex(self)
  local v = potValue(self)
  if kind(e) == "p" then soon(e, 20 + e, v, 0)
  else soon(e, 60 + e - 4, v, 0) end                -- (a TAPE fader too: see TAPE_GAP)
end

function M.state() return S end
return M
