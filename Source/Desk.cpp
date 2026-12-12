// EchoT8pe (the instrument the rest of this repository calls Canyon) - the desk (see Desk.h).
#include "Desk.h"
#include "StageFeed.h"
#include "BinaryData.h"

namespace canyon {
using sf0::Parts;
using sf0::Stage;
using namespace grid;

namespace {
// The six modules as they sit, three by two, each standing a little apart from the next, in a case that is the
// same margin larger than them on all four sides. (A Grid module is 106 mm square; here it is 540 units.)
constexpr float kM = 540.0f, kGap = 14.0f, kPad = 32.0f;
constexpr float kX0 = Stage::kEdgeX + kPad, kY0 = Stage::kEdgeTop + kPad;
static_assert (kX0 + 3.0f * kM + 2.0f * kGap + kPad + Stage::kEdgeX == Stage::kW, "the case is not the same margin wider than its modules at both sides");
static_assert (kY0 + 2.0f * kM + kGap + kPad + Stage::kEdgeBottom == Stage::kH, "the case is not the same margin deeper than its modules front and back");
constexpr float kKnob = 1.7f;                   // a knob here against one of SF-000's (taller, and the row behind it hides what is printed there)
constexpr float kDisc = 19.5f * kKnob;          // the radius of its base, lights and all
constexpr float kCapW = 44.0f, kCapL = 58.0f;   // a fader's cap: across, and along its travel
const juce::uint32 kPlateCol = 0xff232423, kCapCol = 0xff40413E, kRingCol = 0xffE9E6E2, kGlass = 0xff0B0C0B;
const juce::Colour kInk (0xffDAD7D1), kSoft (0xff9C9A95), kRed (0xffFF2A1C), kAmber (0xffFF8C12), kGreen (0xff3BE04E), kBlue (0xff2F72FF);
// The name plate, on the case's front at its left: where a maker's badge goes. It is SF-000's own badge (that face,
// those letters, that white), which SF-000 wears on its top; this case has no room there, and has a front.
// Its left edge is the left module's, above it. (The case is 139 units deep: the plate sits in its upper half, clear
// of the light that comes up the sides from under it.)
constexpr float kNameX = kX0, kNameBelow = 30.0f, kNameH = 40.0f, kNameLetters = 36.0f, kNamePad = 14.0f;
const char* const kName = "EchoT8pe";

juce::Typeface::Ptr face (bool semi)
{
    static juce::Typeface::Ptr m = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedMedium_ttf, BinaryData::BarlowCondensedMedium_ttfSize);
    static juce::Typeface::Ptr s = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedSemiBold_ttf, BinaryData::BarlowCondensedSemiBold_ttfSize);
    return semi ? s : m;
}
juce::Font fontOf (bool semi, float height) { return juce::Font (juce::FontOptions (face (semi)).withHeight (height)); }

// how bright a light of the Grid's is on the screen: its level, 0 to 127, drawn out so that the dim ones can be seen
float glow (int level) { return level <= 0 ? 0.0f : 0.20f + 0.80f * std::sqrt (juce::jlimit (0.0f, 1.0f, (float) level / 127.0f)); }
juce::Colour lit (juce::Colour c, float amount) { return juce::Colour::fromFloatRGBA (c.getFloatRed() * amount, c.getFloatGreen() * amount, c.getFloatBlue() * amount, 1.0f); }

// Where the eye is for each named view, as SF-000 has them: TOP straight down, PLAYER from the player's seat,
// HERO from low at the front left corner. The stage then stands the eye off so that the whole case is in the window.
Stage::Pose poseOf (int view)
{
    Stage::Pose p;
    p.view = view;
    p.turn = view == 2 ? -30.0f : 0.0f;
    p.tilt = view == 0 ? 89.9f : view == 1 ? 56.0f : 31.0f;
    return p;
}

// ---- the colour of a slice of tape: what is on it.
// Its lows are red, its middle green, its highs blue, mixed by how much of each the slice holds (the colours a DJ's
// deck gives a waveform). So a kick is red, a bass line orange, a voice or a chord green to yellow, a snare pale
// green to white, a hat blue, hiss pale blue; and a tape recorded slowly, which has lost its top, has no blue on it.
constexpr double kLowsBelow = 200.0, kHighsAbove = 2500.0;     // Hz, at the speed the stretch was recorded at
// (what lows and highs are multiplied by so that noise with as much in every octave from 20 Hz to 20 kHz as in the
// next, pink noise, comes out with the three alike, and so white: measured through these same filters)
constexpr double kLowsTrim = 1.0 / 1.077, kHighsTrim = 1.0 / 0.953;
// One pole, made the trapezoidal way: right at its corner wherever on the strip that falls, and what passes over it
// (the sound less what passes under) is whole at the top of the range.
struct Pole
{
    double g = 0.0, s = 0.0;
    void set (double cornerOverRate) { const double t = std::tan (3.14159265358979 * std::min (0.49, cornerOverRate)); g = t / (1.0 + t); }
    double under (double x) { const double v = (x - s) * g, y = v + s; s = y + v; return y; }
};
float toLinear (float c) { return c <= 0.04045f ? c / 12.92f : std::pow ((c + 0.055f) / 1.055f, 2.4f); }
float toScreen (float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow (c, 1.0f / 2.4f) - 0.055f; }
juce::Colour tapeColour (const std::array<float, 3>& band, bool paper)
{
    const float most = std::max ({ band[0], band[1], band[2], 1.0e-9f });
    float w[3];
    for (int b = 0; b < 3; ++b) w[b] = std::pow (band[(size_t) b] / most, 1.5f);      // (the most of it decides; a little of another only tints it)
    static const float prim[3][3] = { { 1.00f, 0.16f, 0.11f }, { 0.23f, 0.88f, 0.31f }, { 0.18f, 0.45f, 1.00f } };      // the Grid's own red, green and blue
    float c[3] = { 0.0f, 0.0f, 0.0f };
    for (int b = 0; b < 3; ++b) for (int k = 0; k < 3; ++k) c[k] += w[b] * prim[b][k];
    const float top = std::max ({ c[0], c[1], c[2], 1.0e-6f });
    for (float& k : c) k /= top;
    if (paper)
    {
        // on paper a colour has to be dark to be read: the same hue, deep enough to stand on white (all of it at once is grey)
        float l[3] = { toLinear (c[0]), toLinear (c[1]), toLinear (c[2]) };
        const float lum = 0.2126f * l[0] + 0.7152f * l[1] + 0.0722f * l[2];
        const float scale = std::min (1.0f, 0.17f / std::max (0.01f, lum));
        for (int k = 0; k < 3; ++k) c[k] = toScreen (l[k] * scale);
    }
    return juce::Colour::fromFloatRGBA (c[0], c[1], c[2], 1.0f);
}
} // namespace

Desk::Desk (Player& p) : player (p)
{
    nameFont = fontOf (true, 16.5f);
    valueFont = fontOf (false, 16.0f);
    bigFont = fontOf (true, 20.0f);
    setOpaque (true);
    setWantsKeyboardFocus (true);
    layout();
    shownText.assign ((size_t) kShownControls, juce::String ("\x01"));
    shownCue.fill (-9.0f); shownFrom.fill (-9.0f); shownEdge.fill (-9.0f); shownTape.fill (nullptr); shownArmed.fill (-9); capWas.fill (-9.0f);
    feedStub = std::make_unique<sf0::Engine>();
    stage = std::make_unique<Stage> (*feedStub);
    stage->setDark (true);
    stage->setGlow (Stage::kGlowHue, Stage::kGlowBright, 0.0f);
    stage->onState = [this] { repaint(); };
    stage->attachTo (*this);
    stage->setHome (poseOf (viewNow), false);
    {
        // the name plate: its letters drawn once, finer than they will ever be seen, and handed to the stage
        const juce::Font f (juce::FontOptions (juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedSemiBold_ttf, BinaryData::BarlowSemiCondensedSemiBold_ttfSize)).withHeight (kNameLetters));
        nameW = std::ceil (juce::GlyphArrangement::getStringWidth (f, kName)) + 2.0f * kNamePad;
        const float fine = 8.0f;
        juce::Image art (juce::Image::ARGB, juce::roundToInt (nameW * fine), juce::roundToInt (kNameH * fine), true, juce::SoftwareImageType());
        {
            juce::Graphics g (art);
            g.addTransform (juce::AffineTransform::scale (fine));
            g.setColour (juce::Colour (0xffF6F6F6));
            g.setFont (f);
            g.drawText (kName, juce::Rectangle<float> (0.0f, 0.0f, nameW, kNameH), juce::Justification::centred, false);
        }
        stage->setNamePlate (art, kNameX, nameW, kNameBelow, kNameH);
    }
    {
        // the eight strips of tape keep the colours of what is printed on them in the outline looks too
        std::vector<juce::Rectangle<float>> strips;
        for (const auto& sp : all) if (sp.kind == 'f' && sp.ctl >= 0 && sp.ctl < kVoices * VP_COUNT && sp.ctl % VP_COUNT == VP_TAPE) strips.push_back (tapePane (sp));
        stage->keepColours (strips);
    }
    refresh();
    startTimerHz (60);
}

Desk::~Desk()
{
    stopTimer();
    endClick();
    stage->detach();
}

bool Desk::stageFailed() const { return stage->state() == Stage::State::failed; }
juce::String Desk::stageSays() const { return stage->whyNot(); }

void Desk::setLook (int l)
{
    lookNow = juce::jlimit (0, 3, l);
    shownCue.fill (-9.0f);          // (the tapes are printed again: on paper their colours are deeper)
    refresh();
    static const int ink[4] = { Stage::inkNone, Stage::inkGreen, Stage::inkRed, Stage::inkPaper };
    stage->setInk (ink[lookNow], inkWeight, inkGlow);
    stage->kick();
}

void Desk::setLines (float weight, float glow)
{
    inkWeight = juce::jlimit (0.5f, 1.6f, weight);
    inkGlow = juce::jlimit (0.0f, 1.6f, glow);
    setLook (lookNow);
}

void Desk::setView (int v)
{
    viewNow = juce::jlimit (0, 2, v);
    stage->lookAt (nullptr);
    stage->setHome (poseOf (viewNow), true);
}

void Desk::say (const juce::String& s)
{
    line = s;
    lineAt = juce::Time::getMillisecondCounter();
    ++lineStamp;
}

// ---------------------------------------------------------------------------------------------- where things are
juce::Rectangle<float> Desk::moduleRect (int m) const
{
    const int col = m % 3, row = m / 3;
    return { kX0 + (float) col * (kM + kGap), kY0 + (float) row * (kM + kGap), kM, kM };
}

void Desk::layout()
{
    all.clear();
    for (int m = 0; m < kModules; ++m)
    {
        const auto r = moduleRect (m);
        const char* kinds = gridwire::kKinds[(int) gridwire::kRoleTable[m].module];
        const int n = (int) std::strlen (kinds);
        auto col = [&] (int i) { return r.getX() + kM / 8.0f * (float) (2 * i + 1); };
        for (int e = 0; e < n; ++e)
        {
            Spot s;
            s.module = m; s.element = e; s.kind = kinds[e];
            const int mod = (int) gridwire::kRoleTable[m].module;
            if (mod == gridwire::modEF44)
            {
                if (e < 4) { s.cx = col (e); s.cy = r.getY() + 62.0f; }
                else { s.cx = col (e - 4); s.y0 = r.getY() + 204.0f; s.y1 = r.getY() + 462.0f; s.cy = (s.y0 + s.y1) * 0.5f; }
            }
            else if (mod == gridwire::modEN16) { s.cx = col (e % 4); s.cy = r.getY() + 52.0f + 135.0f * (float) (e / 4); }
            else
            {
                if (e < 4) { s.cx = col (e); s.cy = r.getY() + 62.0f; }
                else if (e < 8) { s.cx = col (e - 4); s.y0 = r.getY() + 190.0f; s.y1 = r.getY() + 346.0f; s.cy = (s.y0 + s.y1) * 0.5f; }
                else { s.cx = col (e - 8); s.cy = r.getY() + 455.0f; }
            }
            for (const Control& c : player.surface)
            {
                if (c.module != m || c.element != e) continue;
                if (c.kind == K_TURN || c.kind == K_ABS) { s.ctl = c.id; s.name = c.name; }
                else if (c.kind == K_PUSH) s.push = c.id;
                else { s.button = c.id; s.name = c.name; }
            }
            all.push_back (s);
        }
    }
}

const Desk::Spot* Desk::spotAt (juce::Point<float> u) const
{
    const Spot* best = nullptr;
    float bestD = 1.0e9f;
    for (const auto& s : all)
    {
        float d = 1.0e9f;
        if (s.kind == 'f') { if (std::abs (u.x - s.cx) < 34.0f && u.y > s.y0 - 40.0f && u.y < s.y1 + 40.0f) d = std::abs (u.x - s.cx); }
        else if (s.kind == 'b') { if (std::abs (u.x - s.cx) < 46.0f && std::abs (u.y - s.cy) < 32.0f) d = 0.0f; }
        else { const float q = u.getDistanceFrom ({ s.cx, s.cy }); if (q < kDisc + 6.0f) d = q; }
        if (d < bestD) { bestD = d; best = &s; }
    }
    return best;
}

// --------------------------------------------------------------------------------------------------- the lights
// What a light the Grid is told to be looks like here: the same palette as the modules' own (grid/canyon.lua).
juce::Colour Desk::ledColour (int state, int level, bool& on) const
{
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto blink = [t] (double hz) { return std::fmod (t * hz, 1.0) < 0.5; };
    on = true;
    switch (state)
    {
        case stLevel:       on = level > 0; return lit (kRed, glow (level));
        case stSelected:    on = level > 0; return lit (kAmber, glow (level));
        case stWait:        return lit (kRed, 0.25f + 0.55f * (float) (0.5 + 0.5 * std::sin (t * 3.1)));
        case stFull:
        case stTaking:      return kRed;
        case stPickupUp:    return lit (kBlue, 0.2f + 0.8f * (float) std::fmod (t * 1.6, 1.0));
        case stPickupDown:  return lit (kBlue, 1.0f - 0.8f * (float) std::fmod (t * 1.6, 1.0));
        case stMuted:       return lit (kBlue, 0.42f);
        case stUndo:        return kBlue;
        case stArmed:       on = blink (2.6); return on ? kRed : juce::Colours::black;
        case stReady:       on = blink (5.2); return on ? kAmber : juce::Colours::black;
        case stFault:       on = blink (5.2); return on ? kRed : juce::Colours::black;
        case stNoHost:      return lit (kRed, 0.2f);
        default:            on = false; return juce::Colours::black;
    }
}

void Desk::buildParts (const Shown& s, bool have)
{
    parts.clear();
    parts.body = true;
    parts.dark = true;
    for (int m = 0; m < kModules; ++m)
    {
        Parts::Plate pl;
        pl.r = moduleRect (m);
        pl.ground = kPlateCol;
        pl.seed = Parts::seedOf (pl.r);
        parts.plates.push_back (pl);
    }
    // where time is: the sixteenth being played, and which voices strike on it
    const bool running = have && s.started != 0 && s.follow != 2;
    const int cyc = std::max (16, s.cycleTicks);
    const long long tick = running ? (((long long) std::floor (s.pos16)) % cyc + cyc) % cyc : 0;
    const int step = (int) (tick % 16);
    std::pair<int, int> bar[kVoices];
    for (int v = 0; v < kVoices; ++v) bar[v] = have ? player.host.bar (v, (int) (tick / 16)) : std::pair<int, int> (0, 0);
    const int shownVoice[2] = { player.host.selected (0), player.host.selected (1) };
    const int look[5] = { player.host.look[0], player.host.look[1], player.host.look[2], player.host.look[3], player.host.look[4] };
    const double now = player.now();

    for (const auto& sp : all)
    {
        const int mod = (int) gridwire::kRoleTable[sp.module].module;
        // ---- its light: what the Grid's own is told, and what the module itself adds as time passes
        bool on = false;
        juce::Colour led = juce::Colours::black;
        if (mod == gridwire::modEN16)
        {
            // one bar of sixteen steps for the voice in hand on that side: amber where it will strike, the pass in red, green where it lands
            const int v = shownVoice[sp.module == 3 ? 0 : 1], i = sp.element;
            const int k = ((bar[v].first >> i) & 1) * 2 + ((bar[v].second >> i) & 1);
            on = true;
            if (running && i == step) led = k >= 2 ? lit (kGreen, glow (look[4])) : k == 1 ? lit (kGreen, glow (look[4] / 2)) : lit (kRed, glow (look[1]));
            else led = k >= 2 ? lit (kAmber, glow (look[2])) : k == 1 ? lit (kAmber, glow (look[3])) : lit (kRed, glow (look[0]));
        }
        else
        {
            const auto st = player.host.light (sp.module, sp.element, now);
            led = ledColour (st.first, st.second, on);
            if (running && mod == gridwire::modEF44 && sp.module != 1 && sp.element < 4)
            {
                const int v = (sp.module == 0 ? 0 : 4) + sp.element;
                if (((bar[v].first | bar[v].second) >> step) & 1) { led = lit (kGreen, glow (look[4])); on = true; }      // that voice is striking
            }
            if (running && sp.button == BTN_STRIKE && st.first == stLevel && step % 4 == 0) { led = lit (kRed, step == 0 ? 1.0f : glow (look[1])); on = true; }
        }

        // (the outline looks have one colour: a light there is filled in or it is not, so only one that stands out
        // is: a step that strikes, the pass, a strike landing, a voice in hand; not one glowing dimly at rest)
        if (lookNow != 0 && std::max ({ led.getRed(), led.getGreen(), led.getBlue() }) < 150) on = false;

        if (sp.kind == 'e' || sp.kind == 'p')
        {
            Parts::Knob k;
            k.cx = sp.cx; k.cy = sp.cy; k.big = true; k.scale = kKnob; k.light = kRingCol;
            float v = have && sp.ctl >= 0 ? pos[(size_t) sp.ctl] : 0.0f;
            int steps = 0;
            const bool stepped = sp.ctl >= 0 && Engine::paramIsStepped (sp.ctl, &steps);
            const int g = sp.ctl - kVoices * VP_COUNT;
            if (stepped && (g == GP_ROOT || g == GP_SHADE || g == GP_CYCLE))
            {
                // a place among a few: one light, where it stands
                const int seg = (int) std::lround (v * 15.0f);
                k.a = (float) seg / 16.0f; k.b = (float) (seg + 1) / 16.0f;
            }
            else { k.a = 0.0f; k.b = v; }
            parts.knobs.push_back (k);
            Parts::Lamp l;
            l.cx = sp.cx - 48.0f; l.cy = sp.cy - 26.0f; l.d = 11.0f; l.colour = led.getARGB(); l.on = on;
            parts.lamps.push_back (l);
        }
        else if (sp.kind == 'f')
        {
            const float v = have && sp.ctl >= 0 ? pos[(size_t) sp.ctl] : 0.0f;
            const float capY = sp.y1 - v * (sp.y1 - sp.y0);
            Parts::Hollow slot;
            slot.cx = sp.cx; slot.cy = sp.cy; slot.round = false; slot.w = 13.0f; slot.h = (sp.y1 - sp.y0) + 28.0f;
            parts.hollows.push_back (slot);
            Parts::Key cap;
            cap.r = { sp.cx - kCapW * 0.5f, capY - kCapL * 0.5f, kCapW, kCapL };
            cap.colour = kCapCol; cap.press = Parts::kUp; cap.glows = false;
            parts.keys.push_back (cap);
            Parts::Lamp l;
            l.cx = sp.cx - 30.0f; l.cy = sp.y0 - 44.0f; l.d = 11.0f; l.colour = led.getARGB(); l.on = on;
            parts.lamps.push_back (l);
            if (sp.ctl >= 0 && sp.ctl < kVoices * VP_COUNT && sp.ctl % VP_COUNT == VP_TAPE)
            {
                Parts::Pane pane;       // the strip of tape that fader moves, beside it
                pane.r = tapePane (sp);
                pane.glass = kGlass;
                parts.panes.push_back (pane);
            }
        }
        else
        {
            Parts::Key key;
            key.r = { sp.cx - 42.0f, sp.cy - 27.0f, 84.0f, 54.0f };
            // (a button at rest is its own cap, as on the Grid, where its light is nearly out; lit, the whole key glows)
            const bool glowing = on && std::max ({ led.getRed(), led.getGreen(), led.getBlue() }) > 120;
            key.colour = glowing ? led.getARGB() : kCapCol;
            key.glows = glowing;
            key.press = (held == &sp && ! eyeDrag) ? Parts::kHeld : Parts::kUp;
            parts.keys.push_back (key);
        }
    }
    parts.settle();
    stage->setParts (parts);
}

// ----------------------------------------------------------------------------------------------------- the print
void Desk::clearUnits (juce::Rectangle<float> r)
{
    const float sc = stage->sheetScale();
    const auto px = (r * sc).getSmallestIntegerContainer().getIntersection (stage->sheet().getBounds());
    if (! px.isEmpty()) stage->sheet().clear (px, juce::Colours::transparentBlack);
}

void Desk::textAt (const juce::String& text, juce::Rectangle<float> r, const juce::Font& f, juce::Colour c)
{
    const float sc = stage->sheetScale();
    clearUnits (r);
    if (text.isNotEmpty())
    {
        juce::Graphics g (stage->sheet());
        g.addTransform (juce::AffineTransform::scale (sc));
        g.setColour (c);
        g.setFont (f);
        g.drawFittedText (text, r.getSmallestIntegerContainer(), juce::Justification::centred, 1, 0.6f);
    }
    stage->sheetChanged ((r * sc).getSmallestIntegerContainer().expanded (1).getIntersection (stage->sheet().getBounds()));
}

// what is printed once: each control's name, over it
void Desk::printStatic()
{
    {
        // the line a fader travels along (the outline looks draw no slot)
        juce::Graphics g (stage->sheet());
        g.addTransform (juce::AffineTransform::scale (stage->sheetScale()));
        g.setColour (kSoft.withAlpha (0.55f));
        for (const auto& sp : all)
            if (sp.kind == 'f') g.fillRect (juce::Rectangle<float> (sp.cx - 1.0f, sp.y0 - 12.0f, 2.0f, (sp.y1 - sp.y0) + 24.0f));
        stage->sheetChanged (stage->sheet().getBounds());
    }
    for (const auto& sp : all)
    {
        juce::Rectangle<float> r;
        // (in front of the thing, nearer the player: seen from there nothing taller stands before it)
        if (sp.kind == 'f') r = { sp.cx - 66.0f, sp.y1 + 34.0f, 132.0f, 17.0f };
        else if (sp.kind == 'b') r = { sp.cx - 66.0f, sp.cy + 31.0f, 132.0f, 17.0f };
        else r = { sp.cx - 66.0f, sp.cy + kDisc + 3.0f, 132.0f, 17.0f };
        textAt (shortName (sp), r, nameFont, kInk);
    }
    printed = true;
}

// what each control is set to, under it, in the instrument's own words (the words the browser screen uses)
void Desk::printValues (const Shown& s, bool have, bool everything, const screen::Described& d)
{
    if (! have) return;
    for (const auto& sp : all)
    {
        const int id = sp.button >= 0 && sp.kind == 'b' ? shownButton (sp.button) : sp.ctl;
        if (id < 0 || id >= kShownControls) continue;
        // (its value and nothing more: what else there is to say about it is in its box while a hand is on it)
        const juce::String text (juce::CharPointer_UTF8 (d.t[id].c_str()));
        if (! everything && shownText[(size_t) id] == text) continue;
        shownText[(size_t) id] = text;
        juce::Rectangle<float> r;
        if (sp.kind == 'f') r = { sp.cx - 66.0f, sp.y1 + 51.0f, 132.0f, 16.0f };
        else if (sp.kind == 'b') r = { sp.cx - 66.0f, sp.cy + 48.0f, 132.0f, 16.0f };
        else r = { sp.cx - 66.0f, sp.cy + kDisc + 20.0f, 132.0f, 16.0f };
        textAt (text, r, valueFont, (d.f[id] & screen::F_ALERT) ? kRed : kSoft);
    }
    // each fader's cap has a line across it, and each TAPE fader its strip
    int f = 0;
    for (const auto& sp : all)
    {
        if (sp.kind != 'f') continue;
        const float v = sp.ctl >= 0 ? pos[(size_t) sp.ctl] : 0.0f;
        const int slot = f++;
        if (! everything && std::abs (v - capWas[(size_t) slot]) < 0.0015f) continue;
        capWas[(size_t) slot] = v;
        const juce::Rectangle<float> lane (sp.cx - kCapW * 0.5f - 1.0f, sp.y0 - kCapL * 0.5f - 2.0f, kCapW + 2.0f, (sp.y1 - sp.y0) + kCapL + 4.0f);
        clearUnits (lane);
        {
            juce::Graphics g (stage->sheet());
            g.addTransform (juce::AffineTransform::scale (stage->sheetScale()));
            const float capY = sp.y1 - v * (sp.y1 - sp.y0);
            g.setColour (kSoft.withAlpha (0.55f));      // (the line it travels along, either side of the cap)
            g.fillRect (juce::Rectangle<float> (sp.cx - 1.0f, sp.y0 - 12.0f, 2.0f, std::max (0.0f, capY - kCapL * 0.5f - (sp.y0 - 12.0f))));
            g.fillRect (juce::Rectangle<float> (sp.cx - 1.0f, capY + kCapL * 0.5f, 2.0f, std::max (0.0f, sp.y1 + 12.0f - (capY + kCapL * 0.5f))));
            g.setColour (kInk);
            g.fillRect (juce::Rectangle<float> (sp.cx - kCapW * 0.5f + 5.0f, capY - 1.5f, kCapW - 10.0f, 3.0f));
        }
        stage->sheetChanged ((lane * stage->sheetScale()).getSmallestIntegerContainer().expanded (1).getIntersection (stage->sheet().getBounds()));
    }
    for (int v = 0; v < kVoices; ++v) printTape (v, s, everything);
}

juce::Rectangle<float> Desk::tapePane (const Spot& sp) const { return { sp.cx + 31.0f, sp.y0 - 14.0f, 26.0f, (sp.y1 - sp.y0) + 28.0f }; }

// What is on a tape: each slice's loudest point, and how much of it is lows, middle and highs. Two splits, each two
// one-pole filters in a row (lows: what passes under the first; highs: what passes over the second; the middle: what
// passes over the first and under the second), placed where 200 Hz and 2.5 kHz are on that stretch of the strip: a
// stretch recorded slowly holds more time in the same length, so every pitch on it sits higher along the strip.
const Desk::TapeLook& Desk::lookAtTape (int voice, const TapeData* t)
{
    TapeLook& out = tapeLooks[(size_t) voice];
    if (out.tape == t) return out;
    out = {};
    out.tape = t;
    const int n = t != nullptr ? std::min ((int) t->sig.size(), t->n) : 0;
    if (n < kTapeSlices) return out;
    const double fs = std::max (8000.0, player.sampleRate());
    std::array<double, kTapeSlices> e[3] {};
    std::array<int, kTapeSlices> count {};
    Pole la1, la2, ha1, ha2, mb1, mb2, hb1, hb2;
    int spanEnd = 0;
    for (int i = 0; i < n; ++i)
    {
        if (i >= spanEnd)
        {
            float rate = 1.0f;
            spanEnd = n;
            for (const auto& sp : t->spans) if (i >= sp.x0 && i < sp.x1) { rate = sp.rate; spanEnd = sp.x1; break; }
            const double perSecond = fs * (double) juce::jlimit (0.01f, 4.0f, rate);        // samples of strip to a second of the sound
            for (Pole* p : { &la1, &la2, &ha1, &ha2 }) p->set (kLowsBelow / perSecond);
            for (Pole* p : { &mb1, &mb2, &hb1, &hb2 }) p->set (kHighsAbove / perSecond);
        }
        const double x = (double) t->sig[(size_t) i];
        const double low = la2.under (la1.under (x)) * kLowsTrim;           // under the first split, twice: the lows
        const double overA = x - ha1.under (x), overA2 = overA - ha2.under (overA);     // over it, twice...
        const double mid = mb2.under (mb1.under (overA2));                  // ...and under the second, twice: the middle
        const double overB = x - hb1.under (x), high = (overB - hb2.under (overB)) * kHighsTrim;       // over the second, twice: the highs
        const size_t j = (size_t) ((long long) i * kTapeSlices / n);
        e[0][j] += low * low; e[1][j] += mid * mid; e[2][j] += high * high;
        ++count[j];
        out.loud[j] = std::max (out.loud[j], std::abs ((float) x));
    }
    for (size_t j = 0; j < (size_t) kTapeSlices; ++j)
        for (size_t k = 0; k < 3; ++k) out.band[j][k] = (float) std::sqrt (e[k][j] / (double) std::max (1, count[j]));
    return out;
}

// A voice's strip of tape, standing beside its fader: the sound on it from the bottom (the start) to the top, each
// slice as wide as it is loud and coloured by what is in it; the head where the reels have brought it; and in red
// the stretch a take has covered so far.
void Desk::printTape (int voice, const Shown& s, bool everything)
{
    const Spot* sp = nullptr;
    for (const auto& a : all) if (a.kind == 'f' && a.ctl == voiceParamId (voice, VP_TAPE)) sp = &a;
    if (sp == nullptr) return;
    const float cue = juce::jlimit (0.0f, 1.0f, s.cue[voice]);
    const int armed = s.armed == voice ? (s.rolling ? 2 : 1) : 0;
    if (! everything && std::abs (cue - shownCue[(size_t) voice]) < 0.002f && s.tape[voice] == shownTape[(size_t) voice] && armed == shownArmed[(size_t) voice]
        && std::abs (s.recFrom - shownFrom[(size_t) voice]) < 0.002f && std::abs (s.recEdge - shownEdge[(size_t) voice]) < 0.002f) return;
    shownCue[(size_t) voice] = cue; shownTape[(size_t) voice] = s.tape[voice]; shownArmed[(size_t) voice] = armed; shownFrom[(size_t) voice] = s.recFrom; shownEdge[(size_t) voice] = s.recEdge;

    const bool paper = lookNow == 3;
    const juce::Rectangle<float> pane = tapePane (*sp);
    const float top = sp->y0, bottom = sp->y1, span = bottom - top;
    const juce::Colour red = paper ? juce::Colour (0xffC4140A) : kRed;
    clearUnits (pane);
    {
        juce::Graphics g (stage->sheet());
        g.addTransform (juce::AffineTransform::scale (stage->sheetScale()));
        const TapeLook& on = lookAtTape (voice, s.tape[voice]);
        float peak = 1.0e-6f;
        for (float l : on.loud) peak = std::max (peak, l);
        if (on.tape != nullptr && peak > 1.0e-5f)
            for (int j = 0; j < kTapeSlices; ++j)
            {
                juce::Colour c = tapeColour (on.band[(size_t) j], paper);
                // (where the tape is as good as silent there is nothing to colour: the thin line there is the tape itself, grey)
                const float there = juce::jlimit (0.0f, 1.0f, (on.loud[(size_t) j] / peak - 0.004f) / 0.016f);
                c = juce::Colour (paper ? 0xffA9A7A1 : 0xff5F5E5A).interpolatedWith (c, there * there * (3.0f - 2.0f * there));
                // (a strip in record stands back: what is coming onto it is what matters, and that is red)
                if (armed) c = paper ? c.interpolatedWith (juce::Colours::white, 0.62f) : lit (c, 0.36f);
                const float w = 2.0f + 18.0f * std::sqrt (on.loud[(size_t) j] / peak);
                const float y = bottom - span * ((float) j + 1.0f) / (float) kTapeSlices;
                g.setColour (c);
                g.fillRect (juce::Rectangle<float> (pane.getCentreX() - w * 0.5f, y + 0.6f, w, span / (float) kTapeSlices - 1.2f));
            }
        if (armed == 2)
        {
            const float a = juce::jlimit (0.0f, 1.0f, std::min (s.recFrom, s.recEdge)), b = juce::jlimit (0.0f, 1.0f, std::max (s.recFrom, s.recEdge));
            g.setColour (red);
            g.fillRect (juce::Rectangle<float> (pane.getX() + 2.0f, bottom - span * b, 3.0f, span * (b - a)));
        }
        // the head: a line right across the strip
        g.setColour (armed ? red : paper ? juce::Colour (0xff101010) : juce::Colour (kRingCol));
        g.fillRect (juce::Rectangle<float> (pane.getX() + 1.0f, bottom - span * cue - 1.5f, pane.getWidth() - 2.0f, 3.0f));
    }
    stage->sheetChanged ((pane * stage->sheetScale()).getSmallestIntegerContainer().expanded (1).getIntersection (stage->sheet().getBounds()));
}

// A control's name as it is printed under it: without its voice's, which the column it stands in says already.
juce::String Desk::shortName (const Spot& sp)
{
    if (sp.ctl >= 0 && sp.ctl < kVoices * VP_COUNT && sp.name.containsChar (' ')) return sp.name.fromFirstOccurrenceOf (" ", false, false);
    return sp.name;
}

void Desk::ease (const Shown& s, bool have, const screen::Described& d)
{
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = posSet ? (float) juce::jlimit (0.0, 0.25, t - posAt) : 1.0f;
    posAt = t;
    const float k = 1.0f - std::exp (-dt / 0.018f);      // (the eye's share of smoothing: under two frames)
    for (int id = 0; id < kNumParams; ++id)
    {
        const float want = ! have ? 0.0f : juce::jlimit (0.0f, 1.0f, d.v[id] >= 0.0f ? d.v[id] : s.value[id]);
        float& p = pos[(size_t) id];
        // (a TAPE fader is drawn where the hand has it, as the head is: no easing at all)
        if (! posSet || std::abs (want - p) < 0.0008f || (id < kVoices * VP_COUNT && id % VP_COUNT == VP_TAPE)) p = want;
        else p += (want - p) * k;
    }
    posSet = have;
}

juce::Image Desk::valueBox (int ctl, const Spot& sp, const screen::Described& d)
{
    const juce::String label = shortName (sp);
    juce::String where = sp.ctl < kVoices * VP_COUNT ? sp.name.upToFirstOccurrenceOf (" ", false, false) : juce::String();
    if (! d.u[ctl].empty()) where << (where.isEmpty() ? "" : "  \xc2\xb7  ") << juce::String (juce::CharPointer_UTF8 (d.u[ctl].c_str()));
    const juce::String value (juce::CharPointer_UTF8 (d.t[ctl].c_str()));
    const float v = pos[(size_t) ctl];
    const bool alert = (d.f[ctl] & screen::F_ALERT) != 0, locked = (d.f[ctl] & screen::F_LOCKED) != 0;
    const juce::String key = label + "|" + value + "|" + where + "|" + juce::String (juce::roundToInt (v * 200.0f)) + (alert ? "a" : "") + (locked ? "l" : "");
    auto& pic = pics[ctl];
    if (pic.key == key && pic.image.isValid()) return pic.image;
    // (light on dark whatever the look: it floats over the instrument. Its colour: red in record, green where the
    // control has caught a place it holds to (the middle, home), else the knobs' own white)
    const juce::Colour accent = alert ? kRed : locked ? kGreen : juce::Colour (kRingCol);
    const juce::Font fLabel = fontOf (true, 15.0f), fWhere = fontOf (false, 12.5f), fValue = fontOf (true, 25.0f);
    auto w = [] (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidth (f, t); };
    const float s = stage->tagScale();
    const float wide = std::max ({ 150.0f, w (fLabel, label) + w (fValue, value) + 44.0f, w (fWhere, where) + 24.0f }), tall = 58.0f;
    juce::Image img (juce::Image::ARGB, juce::roundToInt (wide * s), juce::roundToInt (tall * s), true, juce::SoftwareImageType());
    {
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (s));
        const juce::Rectangle<float> b (0.5f, 0.5f, wide - 1.0f, tall - 1.0f);
        g.setColour (juce::Colour (0xee0D0E0E)); g.fillRoundedRectangle (b, 4.0f);
        g.setColour (juce::Colour (0x38D8D3C8)); g.drawRoundedRectangle (b, 4.0f, 1.0f);
        g.setColour (accent); g.fillRoundedRectangle ({ 0.5f, 0.5f, wide - 1.0f, 2.5f }, 1.2f);
        g.setColour (kInk); g.setFont (fLabel); g.drawText (label, juce::Rectangle<float> (11, 9, wide - 22, 16), juce::Justification::centredLeft, false);
        g.setColour (kSoft); g.setFont (fWhere); g.drawText (where, juce::Rectangle<float> (11, 26, wide - 22, 13), juce::Justification::centredLeft, false);
        g.setColour (accent); g.setFont (fValue); g.drawText (value, juce::Rectangle<float> (11, 7, wide - 22, 30), juce::Justification::centredRight, false);
        const juce::Rectangle<float> track (11, tall - 12.0f, wide - 22, 3.0f);
        g.setColour (juce::Colour (0x30D8D3C8)); g.fillRoundedRectangle (track, 1.5f);
        g.setColour (accent); g.fillRoundedRectangle (track.withWidth (std::max (2.0f, track.getWidth() * v)), 1.5f);
    }
    pic.key = key; pic.image = img; pic.stamp = ++picStamp;
    return img;
}

void Desk::valueBoxes (const Shown&, bool have, const screen::Described& d, std::vector<Stage::Tag>& out)
{
    boxesShown = 0;
    if (! have) return;
    const double now = player.now();
    // the one in the hand on the screen stays up while it is held; one moved from the Grid, for a moment after
    if (held != nullptr && ! eyeDrag && held->ctl >= 0 && (held->kind != 'e' || dragged)) player.moved (held->ctl);
    struct Moved { const Spot* sp; double at; };
    std::vector<Moved> moved;
    for (const auto& sp : all)
    {
        if (sp.ctl < 0 || sp.ctl >= kNumParams || sp.kind == 'b') continue;
        const double at = player.movedAt (sp.ctl);
        if (at > 0.0 && now - at < 1.3) moved.push_back ({ &sp, at });
    }
    std::sort (moved.begin(), moved.end(), [] (const Moved& a, const Moved& b) { return a.at > b.at; });
    if (moved.size() > 3) moved.resize (3);
    boxesShown = (int) moved.size();
    for (const auto& m : moved)
    {
        const Spot& sp = *m.sp;
        Stage::Tag t;
        t.id = 100 + sp.ctl;
        t.image = valueBox (sp.ctl, sp, d);
        t.stamp = pics[sp.ctl].stamp;
        t.x = sp.cx;
        // (a fader's box rides over its cap)
        t.y = sp.kind == 'f' ? sp.y1 - pos[(size_t) sp.ctl] * (sp.y1 - sp.y0) : sp.cy;
        t.height = stage->heightAt (t.x, t.y);
        t.reach = sp.kind == 'f' ? kCapL * 0.6f : kDisc;
        out.push_back (std::move (t));
    }
}

// While the session is being recorded: a red sign at the head of the window, with how long it has been going, its
// dot breathing. (The PULSE knob's light blinks red as well, on the screen and on the Grid.)
void Desk::recordingSign (std::vector<Stage::Tag>& out)
{
    if (! player.recording() && pretendSecs < 0.0) return;
    const double secs = pretendSecs >= 0.0 ? pretendSecs : player.recordedSeconds();
    const int whole = (int) secs;
    const juce::String time = juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2);
    const int breath = (int) std::lround (3.5 + 3.5 * std::cos (juce::Time::getMillisecondCounterHiRes() * 0.001 * juce::MathConstants<double>::twoPi / 1.6));
    const juce::String key = time + "|" + juce::String (breath);
    auto& pic = pics[-5];
    if (pic.key != key || ! pic.image.isValid())
    {
        const float s = stage->tagScale();
        const juce::Font big = fontOf (true, 22.0f), small = fontOf (false, 13.0f);
        const juce::String word = "RECORDING", hint = "R, or hold PULSE, to stop";
        const float wide = 30.0f + 18.0f + juce::GlyphArrangement::getStringWidth (big, word + "  " + time) + 18.0f, tall = 56.0f;
        juce::Image img (juce::Image::ARGB, juce::roundToInt (wide * s), juce::roundToInt (tall * s), true, juce::SoftwareImageType());
        {
            juce::Graphics g (img);
            g.addTransform (juce::AffineTransform::scale (s));
            const juce::Rectangle<float> b (1.0f, 1.0f, wide - 2.0f, tall - 2.0f);
            g.setColour (juce::Colour (0xf2140707)); g.fillRoundedRectangle (b, 6.0f);
            g.setColour (kRed); g.drawRoundedRectangle (b, 6.0f, 2.0f);
            g.setColour (kRed.withAlpha (0.45f + 0.55f * (float) breath / 7.0f)); g.fillEllipse (16.0f, 11.0f, 18.0f, 18.0f);
            g.setColour (kRed); g.setFont (big); g.drawText (word, juce::Rectangle<float> (44, 6, wide - 54, 28), juce::Justification::centredLeft, false);
            g.setColour (kInk); g.drawText (time, juce::Rectangle<float> (44, 6, wide - 58, 28), juce::Justification::centredRight, false);
            g.setColour (kSoft); g.setFont (small); g.drawText (hint, juce::Rectangle<float> (16, 34, wide - 32, 16), juce::Justification::centredLeft, false);
        }
        pic.key = key; pic.image = img; pic.stamp = ++picStamp;
    }
    Stage::Tag t;
    t.id = 5; t.image = pic.image; t.stamp = pic.stamp; t.place = Stage::Tag::fixed;
    t.px = { (float) getWidth() * 0.5f, 14.0f + 56.0f };
    out.push_back (std::move (t));
}

void Desk::refresh()
{
    Shown s;
    const bool have = player.feed.latest (s);
    screen::Described d;
    for (float& v : d.v) v = -1.0f;
    if (have) screen::describe (s, d);
    ease (s, have, d);
    buildParts (s, have);
    const bool first = ! printed;
    if (first) printStatic();
    printValues (s, have, first, d);

    std::vector<Stage::Tag> tags;
    valueBoxes (s, have, d, tags);
    recordingSign (tags);
    // the line at the foot of the window
    if (line.isNotEmpty() && juce::Time::getMillisecondCounter() - lineAt < 7000)
    {
        const float sc = stage->tagScale();
        const juce::Font f = fontOf (false, 17.0f * sc);
        const int w = (int) std::ceil (juce::GlyphArrangement::getStringWidth (f, line)) + (int) (28.0f * sc), h = (int) (30.0f * sc);
        Stage::Tag t;
        t.id = 1; t.stamp = lineStamp;
        t.image = juce::Image (juce::Image::ARGB, std::max (8, w), std::max (8, h), true, juce::SoftwareImageType());
        {
            juce::Graphics g (t.image);
            g.setColour (juce::Colour (0xE6101110));
            g.fillRoundedRectangle (t.image.getBounds().toFloat(), 6.0f * sc);
            g.setColour (kInk);
            g.setFont (f);
            g.drawText (line, t.image.getBounds(), juce::Justification::centred, false);
        }
        t.place = Stage::Tag::fixed;
        t.px = { (float) getWidth() * 0.5f, (float) getHeight() - 14.0f };
        tags.push_back (std::move (t));
    }
    stage->setTags (std::move (tags));
}

void Desk::timerCallback()
{
    // a knob held still is a press held: the module says so after a moment, and so does this
    if (held != nullptr && ! eyeDrag && (held->kind == 'e') && ! dragged && ! pushSent && held->push >= 0
        && juce::Time::getMillisecondCounter() - downMs > 220)
    { player.push (held->push, true); pushSent = true; }
    if (clickDown >= 0 && juce::Time::getMillisecondCounter() - clickMs >= 60) endClick();
    refresh();
}

juce::Image Desk::shot (int timeoutMs)
{
    refresh();
    stage->settle();
    return stage->capture (timeoutMs);
}

void Desk::resized() { if (stage != nullptr) stage->setHome (poseOf (viewNow), false); }

void Desk::paint (juce::Graphics& g)
{
    // (the stage draws over this; it is seen only while the stage starts, or if it cannot)
    g.fillAll (juce::Colour (0xff0E0F0E));
    if (stage != nullptr && stage->state() == Stage::State::failed)
    {
        g.setColour (kInk);
        g.setFont (fontOf (false, 18.0f));
        g.drawFittedText ("EchoT8pe is playing, but the 3D desk could not start on this machine:\n" + stage->whyNot(), getLocalBounds().reduced (40), juce::Justification::centred, 4);
    }
}

// ------------------------------------------------------------------------------------------------------ the hand
void Desk::mouseDown (const juce::MouseEvent& e)
{
    lastDrag = e.position;
    dragged = false; pushSent = false; turned = 0.0f;
    downAt = e.position;
    downMs = juce::Time::getMillisecondCounter();
    held = (e.mods.isRightButtonDown() || e.mods.isAltDown() || e.mods.isMiddleButtonDown() || ! stage->ready()) ? nullptr : spotAt (stage->unitsAt (e.position));
    eyeDrag = held == nullptr;
    if (eyeDrag) return;
    if (held->ctl >= 0) player.host.touch (held->ctl);
    if (held->kind == 'b') player.press (held->button, true);
    else if (held->ctl >= 0) downValue = player.engine.param (held->ctl);
}

void Desk::mouseDrag (const juce::MouseEvent& e)
{
    if (eyeDrag)
    {
        const auto d = e.position - lastDrag;
        lastDrag = e.position;
        if (e.mods.isShiftDown() || e.mods.isMiddleButtonDown()) stage->slide (d.x, d.y);
        else stage->turn (d.x, d.y);
        return;
    }
    if (held == nullptr) return;
    if (e.position.getDistanceFrom (downAt) > 3.0f) dragged = true;
    if (! dragged || pushSent) return;
    // (until it has moved far enough to be a drag nothing is counted, and then all of it is: the first move that
    // counts is measured from where the button went down)
    const auto d = e.position - lastDrag;
    lastDrag = e.position;
    if (held->kind == 'e')
    {
        // up is more; one detent to every five points of travel
        turned += -d.y / 5.0f;
        const bool stepped = Engine::paramIsStepped (held->ctl);
        if (stepped) { const float whole = std::trunc (turned); if (whole != 0.0f) { player.turn (held->ctl, whole); turned -= whole; } }
        else { player.turn (held->ctl, turned); turned = 0.0f; }
    }
    else if (held->kind == 'p')
    {
        downValue = juce::jlimit (0.0f, 1.0f, downValue - d.y / 220.0f);
        player.move (held->ctl, downValue);
    }
    else if (held->kind == 'f')
    {
        const float y = stage->unitsAt (e.position).y;
        player.move (held->ctl, (held->y1 - y) / (held->y1 - held->y0));
    }
}

void Desk::mouseUp (const juce::MouseEvent&)
{
    const Spot* was = held;
    const bool eye = eyeDrag;
    held = nullptr; eyeDrag = false;
    if (eye || was == nullptr) return;
    if (was->kind == 'b') { player.press (was->button, false); return; }
    if (was->kind == 'e' && was->push >= 0)
    {
        if (pushSent) player.push (was->push, false);
        else if (! dragged)
        {
            // a click: a short press (let go again by the timer, a moment on)
            endClick();
            clickDown = was->push;
            clickMs = juce::Time::getMillisecondCounter();
            player.push (clickDown, true);
        }
    }
}

void Desk::endClick()
{
    if (clickDown >= 0) player.push (clickDown, false);
    clickDown = -1;
}

void Desk::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) { stage->closer (w.deltaY * 6.0f); }

// ------------------------------------------------------------------------------------------------ sounds let go on it
int Desk::voiceAt (juce::Point<float> points) const
{
    if (! stage->ready()) return -1;
    const auto u = stage->unitsAt (points);
    // (its strip of tape first: that is beside the fader, where no control is)
    for (const auto& sp : all)
        if (sp.kind == 'f' && sp.ctl >= 0 && sp.ctl < kVoices * VP_COUNT && sp.ctl % VP_COUNT == VP_TAPE && tapePane (sp).expanded (6.0f, 10.0f).contains (u)) return sp.ctl / VP_COUNT;
    const Spot* sp = spotAt (u);
    return sp != nullptr && sp->ctl >= 0 && sp->ctl < kVoices * VP_COUNT ? sp->ctl / VP_COUNT : -1;
}

bool Desk::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files) if (juce::File (f).isDirectory() || soundFile (f.toStdString())) return true;
    return false;
}

void Desk::fileDragMove (const juce::StringArray& files, int x, int y)
{
    if (files.size() == 1 && juce::File (files[0]).isDirectory()) { say ("let go: the folder \"" + juce::File (files[0]).getFileName() + "\" is laid on as a set"); return; }
    const int v = voiceAt ({ (float) x, (float) y });
    say (v >= 0 ? "let go: onto " + juce::String (voiceDef (v).name) + (files.size() > 1 ? " and the voices after it" : "")
                : "over one of a voice's controls, or its strip of tape, to lay the sound on that voice");
}

void Desk::filesDropped (const juce::StringArray& files, int x, int y)
{
    juce::Array<juce::File> sounds;
    for (const auto& f : files)
    {
        const juce::File file (f);
        if (file.isDirectory()) { player.loadSetFrom (file); return; }       // a folder is a set
        if (soundFile (f.toStdString())) sounds.add (file);
    }
    if (sounds.isEmpty()) return;
    const int v = voiceAt ({ (float) x, (float) y });
    if (v < 0) { say ("not laid on: let a sound go over one of a voice's controls, or its strip of tape"); return; }
    sounds.sort();
    player.loadFilesOnto (v, sounds);
}

// ------------------------------------------------------------------------------------------------ for the checks
juce::Rectangle<float> Desk::namePlate() const { return { kNameX, kNameBelow, nameW, kNameH }; }
juce::Point<float> Desk::namePlatePoint (float along, float down) const
{
    // (its face: Stage::kNameProud out from the case's front, which is kEdgeBottom inside the screen's units)
    return stage->pointsOf (kNameX + along * nameW, Stage::kH - Stage::kEdgeBottom + Stage::kNameProud, -(kNameBelow + down * kNameH));
}

juce::Point<float> Desk::pointOf (const juce::String& name, float setting) const
{
    for (const auto& s : all)
        if (s.name == name)
        {
            float y = s.cy;
            if (s.kind == 'f') y = s.y1 - (setting < 0.0f ? juce::jlimit (0.0f, 1.0f, player.engine.param (s.ctl)) : setting) * (s.y1 - s.y0);
            return stage->pointsOf (s.cx, y, stage->heightAt (s.cx, y));
        }
    return { -1.0f, -1.0f };
}

juce::String Desk::nameAt (juce::Point<float> points) const
{
    const Spot* s = spotAt (stage->unitsAt (points));
    return s != nullptr ? s->name : juce::String();
}

juce::Colour Desk::tapeColourAt (int voice, float where, juce::Point<float>* points)
{
    Shown s;
    const Spot* sp = nullptr;
    for (const auto& a : all) if (a.kind == 'f' && a.ctl == voiceParamId (voice, VP_TAPE)) sp = &a;
    if (sp == nullptr || ! player.feed.latest (s)) return {};
    const TapeLook& on = lookAtTape (voice, s.tape[voice]);
    const int j = juce::jlimit (0, kTapeSlices - 1, (int) (where * (float) kTapeSlices));
    if (points != nullptr)
    {
        const float x = tapePane (*sp).getCentreX(), y = sp->y1 - (sp->y1 - sp->y0) * ((float) j + 0.5f) / (float) kTapeSlices;
        *points = stage->pointsOf (x, y, stage->heightAt (x, y));
    }
    return tapeColour (on.band[(size_t) j], lookNow == 3);
}

void Desk::hand (juce::Point<float> from, juce::Point<float> to, int moves)
{
    auto at = [this, from] (juce::Point<float> p, bool moved)
    {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0.5f,
                                 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, moved);
    };
    mouseDown (at (from, false));
    if (from != to)
        for (int i = 1; i <= moves; ++i) mouseDrag (at (from + (to - from) * ((float) i / (float) moves), true));
    mouseUp (at (to, from != to));
    // (a click is let go by the timer; here, where no time passes of itself, it is waited out and let go)
    if (clickDown >= 0) { juce::Thread::sleep (70); endClick(); }
}

} // namespace canyon
