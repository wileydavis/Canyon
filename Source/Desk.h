#pragma once
// EchoT8pe (the instrument the rest of this repository calls Canyon) - the desk: the six Grid modules as they sit,
// drawn by SF-000's 3D stage. Every knob, fader and button is where it is on the Grid; its light is the light the
// Grid's own is told to be; what it is set to is printed under it. The hand on the screen does what the hand on the
// module does.
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <map>
#include <memory>

#include "Parts.h"
#include "Stage.h"
#include "Player.h"
#include "../app/Screen.h"

namespace canyon {

class Desk : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Desk (Player&);
    ~Desk() override;

    // The look: 0 lit, 1 green outline, 2 red outline, 3 day outline (SF-000's four).
    void setLook (int);
    int look() const { return lookNow; }
    void setView (int);                             // 0 TOP, 1 PLAYER, 2 HERO
    int view() const { return viewNow; }
    // The outline looks' lines: how wide (1: as SF-000 draws them) and how much they glow on the dark grounds (1: as SF-000's do).
    static constexpr float kLineWeight = 0.85f, kLineGlow = 0.6f;
    void setLines (float weight, float glow);
    float lineWeight() const { return inkWeight; }
    float lineGlow() const { return inkGlow; }
    void say (const juce::String&);                 // a line at the foot of the window, for a few seconds
    bool stageFailed() const;
    juce::String stageSays() const;

    // For the checks and for pictures: lay everything out from the newest picture of the engine and wait for the
    // stage to have drawn it.
    juce::Image shot (int timeoutMs = 30000);
    void refresh();

    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // Sounds dropped on the window. A folder is a set (a voice's name in a file's name, else in order). A sound file
    // let go over anything of a voice's (its strip of tape, one of its knobs) goes on that voice's strip; several go
    // on that voice and the ones after it, in the order of their names.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    int voiceAt (juce::Point<float> points) const;     // the voice whose control or strip is there, or -1

    // For the checks: a hand on the window, as the pointer would be. From one point (points of this component) to
    // another in a few moves, the button down all the way; a click if the two are the same point.
    void hand (juce::Point<float> from, juce::Point<float> to, int moves = 8);
    // where a control is on the window now (a fader: where its cap would be at that setting, 0 to 1)
    juce::Point<float> pointOf (const juce::String& name, float setting = -1.0f) const;
    juce::String nameAt (juce::Point<float> points) const;
    juce::Rectangle<float> moduleBox (int module) const { return moduleRect (module); }     // a module's faceplate, in the stage's units
    // the colour printed on a voice's strip of tape at a place along it (0 its start, 1 its end), and where on the window that is
    juce::Colour tapeColourAt (int voice, float where, juce::Point<float>* points = nullptr);
    // the name plate on the case's front: where along the front it is and how far below the case's top (the stage's
    // units: x, below, width, height), and where a place on its face (0 to 1 along it, 0 to 1 down it) is on the window
    juce::Rectangle<float> namePlate() const;
    juce::Point<float> namePlatePoint (float along, float down) const;
    // the line at the foot of the window, as it stands (for the checks: empty once it has been cleared)
    juce::String foot() const { return line; }
    // how many value boxes are up (as of the last frame); and the recording sign shown as if recording (secs < 0: as it is)
    int boxesUp() const { return boxesShown; }
    void pretendRecording (double secs) { pretendSecs = secs; }

    // where things are, in the stage's units (for the checks)
    struct Spot { int module = 0, element = 0; char kind = 'e'; float cx = 0, cy = 0; float y0 = 0, y1 = 0; int ctl = -1, push = -1, button = -1; juce::String name; };
    const std::vector<Spot>& spots() const { return all; }

private:
    void timerCallback() override;
    void layout();
    void buildParts (const Shown&, bool have);
    void printStatic();
    void printValues (const Shown&, bool have, bool everything, const screen::Described&);
    void printTape (int voice, const Shown&, bool everything);
    // What is on a strip of tape, in slices from its start to its end: how loud each slice is, and how its sound
    // divides between lows, middle and highs. Worked out once for each tape (a tape does not change; a take makes a new one).
    static constexpr int kTapeSlices = 66;
    struct TapeLook { const TapeData* tape = nullptr; std::array<float, kTapeSlices> loud {}; std::array<std::array<float, 3>, kTapeSlices> band {}; };
    const TapeLook& lookAtTape (int voice, const TapeData*);
    juce::Rectangle<float> tapePane (const Spot&) const;
    static juce::String shortName (const Spot&);
    juce::Colour ledColour (int state, int level, bool& on) const;
    const Spot* spotAt (juce::Point<float> units) const;
    juce::Rectangle<float> moduleRect (int module) const;
    void clearUnits (juce::Rectangle<float> r);
    // What each control is drawn at: the place the browser screen drew it at (a stepped knob at its step), eased
    // toward over a few frames so that the hand's small jumps and the Grid's 40 ms steps do not show as jerks.
    void ease (const Shown&, bool have, const screen::Described&);
    std::array<float, kNumParams> pos {};
    bool posSet = false;
    double posAt = 0.0;
    // the boxes with a value in them, over the knobs and faders a hand has just moved (as SF-000's)
    void valueBoxes (const Shown&, bool have, const screen::Described&, std::vector<sf0::Stage::Tag>&);
    juce::Image valueBox (int ctl, const Spot&, const screen::Described&);
    struct Pic { juce::String key; juce::Image image; juce::uint32 stamp = 0; };
    std::map<int, Pic> pics;
    int boxesShown = 0;
    double pretendSecs = -1.0;
    juce::uint32 picStamp = 100;
    // the sign that the session is being recorded, at the head of the window
    void recordingSign (std::vector<sf0::Stage::Tag>&);
    void textAt (const juce::String&, juce::Rectangle<float> r, const juce::Font&, juce::Colour);

    Player& player;
    std::unique_ptr<sf0::Engine> feedStub;
    std::unique_ptr<sf0::Stage> stage;
    sf0::Parts parts;
    std::vector<Spot> all;
    juce::Font nameFont { juce::FontOptions() }, valueFont { juce::FontOptions() }, bigFont { juce::FontOptions() };
    float nameW = 0.0f;                 // how wide the name plate is: its name, and room either side
    int lookNow = 0, viewNow = 1;
    float inkWeight = kLineWeight, inkGlow = kLineGlow;
    std::array<TapeLook, kVoices> tapeLooks;
    bool printed = false;
    // what was last printed, so that only what changed is printed again
    std::vector<juce::String> shownText;
    std::array<float, kVoices> shownCue {}, shownFrom {}, shownEdge {};
    std::array<const void*, kVoices> shownTape {};
    std::array<int, kVoices> shownArmed {};
    std::array<float, 16> capWas {};
    // the hand
    const Spot* held = nullptr;
    juce::Point<float> downAt;
    float downValue = 0.0f, turned = 0.0f;
    bool dragged = false, pushSent = false, eyeDrag = false;
    juce::uint32 downMs = 0;
    int clickDown = -1;                 // a knob clicked: its press is down until the timer lets it go
    juce::uint32 clickMs = 0;
    void endClick();
    juce::Point<float> lastDrag;
    // the line at the foot
    juce::String line;
    juce::uint32 lineAt = 0, lineStamp = 0;
};

} // namespace canyon
