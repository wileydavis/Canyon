// EchoT8pe - the instrument with a window (the rest of this repository calls the instrument Canyon: the engine, the
// Grid profiles and the command-line player keep that name): the engine and the Grid as the command-line Canyon has
// them (Player.h), and the six modules drawn by SF-000's 3D stage (Desk.h).
//
//   EchoT8pe                    play
//   EchoT8pe --shot out.png     draw the desk to a picture and quit (no sound card is opened)
//       --look 0|1|2|3          lit, green outline, red outline, day outline
//       --view top|player|hero  where the eye is
//       --lines WEIGHT,GLOW     the outline looks' lines (1,1: as SF-000 draws them)
//       --size WxH              the window's size, in points
//       --play SECONDS          let that much time run first, from a STRIKE, so the lights are mid-bar
//       --data DIR              where sessions are kept (default: the same place the command-line Canyon uses)
//   EchoT8pe --check            the app's own checks, on a display, with no sound card: the stage starts, every
//                               control is found under the pointer where it is drawn, a hand on the screen moves
//                               what it should, a set loads and saves, the four looks draw, the session is written
//       --pictures DIR          ...and keep the pictures the checks took of the four looks there
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "Desk.h"
#include "Player.h"
#include "../engine/Wav.h"
#include "../app/Samples.h"
#include "../app/GridCheck.h"       // (for the app's own checks: a module imagined, to speak to the player as a Grid would)

namespace canyon {

static const char* const kAppName = "EchoT8pe";
static const char* const kAppTitle = "EchoT8pe 0.12.1";

#if JUCE_LINUX
// (From SF-000, for the checks on Linux.) An X server with no window manager (Xvfb) has never heard the names of
// the window manager's properties; JUCE asking after one then draws an error that can lock the message thread
// and the drawing thread against each other. Saying the names first makes the server answer "not set".
static void nameTheWindowManagersProperties()
{
    static juce::DynamicLibrary x11;
    if (! x11.open ("libX11.so.6")) return;
    using Open = void* (*) (const char*);
    using Intern = unsigned long (*) (void*, const char*, int);
    using Close = int (*) (void*);
    const auto open = (Open) x11.getFunction ("XOpenDisplay");
    const auto intern = (Intern) x11.getFunction ("XInternAtom");
    const auto close = (Close) x11.getFunction ("XCloseDisplay");
    if (open == nullptr || intern == nullptr) return;
    if (void* display = open (nullptr))
    {
        for (const char* name : { "WM_PROTOCOLS", "WM_TAKE_FOCUS", "WM_DELETE_WINDOW", "WM_CHANGE_STATE", "WM_STATE",
                                  "_NET_WM_PING", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL", "_NET_WM_WINDOW_TYPE_COMBO",
                                  "_NET_WM_STATE", "_NET_WM_STATE_HIDDEN", "_NET_WM_STATE_FULLSCREEN", "_NET_WM_ALLOWED_ACTIONS",
                                  "_NET_FRAME_EXTENTS", "_NET_WORKAREA", "_MOTIF_WM_HINTS" })
            intern (display, name, 0);
        if (close != nullptr) close (display);      // (the names stay known to the server after this connection has gone)
    }
}
#endif

// ------------------------------------------------------------------------------------------------------- menus
class Menus : public juce::MenuBarModel
{
public:
    Menus (Player& p, Desk& d, juce::DocumentWindow& w) : player (p), desk (d), window (w) {}

    juce::StringArray getMenuBarNames() override { return { "View", "Sets", "Session", "Setup" }; }

    juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
    {
        juce::PopupMenu m;
        if (index == 0)
        {
            m.addItem (101, "Top                1", true, desk.view() == 0);
            m.addItem (102, "Player             2", true, desk.view() == 1);
            m.addItem (103, "Hero               3", true, desk.view() == 2);
            m.addSeparator();
            m.addItem (110, "Lit", true, desk.look() == 0);
            m.addItem (111, "Green outline", true, desk.look() == 1);
            m.addItem (112, "Red outline", true, desk.look() == 2);
            m.addItem (113, "Day outline", true, desk.look() == 3);
            m.addItem (114, "Next look          L");
            m.addSeparator();
            m.addItem (115, "Outline: finer lines     (now " + juce::String (desk.lineWeight(), 2) + ")", desk.lineWeight() > 0.51f);
            m.addItem (116, "Outline: heavier lines", desk.lineWeight() < 1.59f);
            m.addItem (117, "Outline: less glow       (now " + juce::String (desk.lineGlow(), 1) + ")", desk.lineGlow() > 0.01f);
            m.addItem (118, "Outline: more glow", desk.lineGlow() < 1.59f);
            m.addSeparator();
            m.addItem (120, "Full screen        F", true, window.isFullScreen());
        }
        else if (index == 1)
        {
            sets = Player::setsDir().findChildFiles (juce::File::findDirectories, false);
            sets.sort();
            int id = 1000;
            for (const auto& f : sets) m.addItem (id++, f.getFileName());
            if (sets.isEmpty()) m.addItem (999, "(no sets yet: a set is a folder of up to eight sounds)", false);
            m.addSeparator();
            m.addItem (201, "Open a folder of sounds...");
            m.addItem (202, "Save these tapes as a set...");
            m.addItem (203, "Show the Sets folder");
        }
        else if (index == 2)
        {
            m.addItem (301, player.recording() ? "Stop recording     R" : "Record the session R", true, player.recording());
            m.addItem (302, "Show the recordings");
            m.addSeparator();
            m.addItem (303, "Start afresh next time (starter sounds, every knob as first made)", true, startAfresh != nullptr && startAfresh());
        }
        else
        {
            m.addItem (401, "Sound card...");
            m.addItem (402, "Find the Grid");
            m.addSeparator();
            m.addItem (403, "Grid lights 5 ms earlier   (now " + juce::String (player.lightOffsetMs.load(), 0) + " ms)");
            m.addItem (404, "Grid lights 5 ms later");
            m.addSeparator();
            m.addItem (405, player.deviceLine(), false);
            m.addItem (406, player.gridLine(), false);
            m.addSeparator();
            m.addItem (407, "Show the log", showLog != nullptr);
        }
        return m;
    }

    void menuItemSelected (int id, int) override
    {
        if (id >= 101 && id <= 103) desk.setView (id - 101);
        else if (id >= 110 && id <= 113) desk.setLook (id - 110);
        else if (id == 114) desk.setLook ((desk.look() + 1) % 4);
        else if (id >= 115 && id <= 118)
        {
            desk.setLines (desk.lineWeight() + (id == 115 ? -0.05f : id == 116 ? 0.05f : 0.0f), desk.lineGlow() + (id == 117 ? -0.1f : id == 118 ? 0.1f : 0.0f));
            desk.say ("outline: lines " + juce::String (desk.lineWeight(), 2) + ", glow " + juce::String (desk.lineGlow(), 1) + "   (SF-000 draws them at 1.00 and 1.0)");
        }
        else if (id == 120) window.setFullScreen (! window.isFullScreen());
        else if (id >= 1000 && id - 1000 < sets.size()) player.loadSetFrom (sets[id - 1000]);
        else if (id == 201) openFolder();
        else if (id == 202) saveSet();
        else if (id == 203) { Player::setsDir().createDirectory(); Player::setsDir().revealToUser(); }
        else if (id == 301) player.toggleRecording();
        else if (id == 302) { Player::sessionsDir().createDirectory(); Player::sessionsDir().revealToUser(); }
        else if (id == 303 && setStartAfresh != nullptr && startAfresh != nullptr)
        {
            setStartAfresh (! startAfresh());
            desk.say (startAfresh() ? "the next time EchoT8pe is opened it starts afresh; this session is set aside then, not lost" : "the next time EchoT8pe is opened it is where you stopped");
        }
        else if (id == 401) soundCard();
        else if (id == 402) { player.openGrid(); desk.say (player.gridLine()); }
        else if (id == 403 || id == 404) { player.lightOffsetMs = juce::jlimit (-300.0, 300.0, player.lightOffsetMs.load() + (id == 403 ? -5.0 : 5.0)); desk.say ("Grid lights: " + juce::String (player.lightOffsetMs.load(), 0) + " ms against the sound"); }
        else if (id == 407 && showLog != nullptr) showLog();
        menuItemsChanged();
    }

    void openFolder()
    {
        Player::setsDir().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("A folder of sounds: up to eight files, one to a voice", Player::setsDir());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& c) { if (c.getResult().isDirectory()) player.loadSetFrom (c.getResult()); });
    }
    void saveSet()
    {
        Player::setsDir().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save these eight tapes as a set: name its folder",
                                                       Player::setsDir().getChildFile ("set " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M")));
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) player.saveSetTo (c.getResult()); });
    }
    void soundCard()
    {
        auto* sel = new juce::AudioDeviceSelectorComponent (player.devices, 0, 1, 2, 2, false, false, true, false);
        sel->setSize (520, 420);
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = "EchoT8pe: sound card";
        o.dialogBackgroundColour = juce::Colour (0xff1B1C1B);
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    }

    // whether the next start is to be afresh, kept by the app between runs
    std::function<bool()> startAfresh;
    std::function<void (bool)> setStartAfresh;
    // the log is shown where it lies (it is the app's to know where)
    std::function<void()> showLog;

private:
    Player& player;
    Desk& desk;
    juce::DocumentWindow& window;
    juce::Array<juce::File> sets;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ------------------------------------------------------------------------------------------------- the window
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (Player& p, int w, int h) : juce::DocumentWindow (kAppTitle, juce::Colour (0xff0E0F0E), juce::DocumentWindow::allButtons), player (p)
    {
        setUsingNativeTitleBar (true);
        desk = new Desk (player);
        desk->setSize (w, h);
        setContentOwned (desk, true);
        setResizable (true, false);
        menus = std::make_unique<Menus> (player, *desk, *this);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (menus.get());
       #else
        setMenuBar (menus.get());
       #endif
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        desk->grabKeyboardFocus();
    }
    ~MainWindow() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
        if (c == '1' || c == '2' || c == '3') { desk->setView ((int) (c - '1')); return true; }
        if (c == 'l') { desk->setLook ((desk->look() + 1) % 4); return true; }
        if (c == 'f') { setFullScreen (! isFullScreen()); return true; }
        if (c == 'r') { player.toggleRecording(); return true; }
        if (k == juce::KeyPress::spaceKey) { player.press (BTN_STRIKE, true); player.press (BTN_STRIKE, false); return true; }
        return false;
    }
    Desk* desk = nullptr;
    Menus* theMenus() { return menus.get(); }

private:
    Player& player;
    std::unique_ptr<Menus> menus;
};

// ---------------------------------------------------------------------------------------------------- the app
class EchoT8peApp : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override    { return kAppName; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        const juce::StringArray args = juce::JUCEApplication::getCommandLineParameterArray();
        auto value = [&] (const char* name, const juce::String& otherwise) { const int i = args.indexOf (name); return i >= 0 && i + 1 < args.size() ? args[i + 1] : otherwise; };
        juce::ignoreUnused (commandLine);
        shotPath = value ("--shot", {});
        checking = args.contains ("--check");
        pictures = value ("--pictures", {});
        const bool shot = shotPath.isNotEmpty() || checking;
       #if JUCE_LINUX
        nameTheWindowManagersProperties();
       #endif
        int w = 1440, h = 900;
        if (const auto size = value ("--size", {}); size.containsChar ('x')) { w = size.upToFirstOccurrenceOf ("x", false, true).getIntValue(); h = size.fromFirstOccurrenceOf ("x", false, true).getIntValue(); }
        else if (! shot)
            if (const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) { w = juce::jmin (1728, d->userArea.getWidth() - 40); h = juce::jmin (1117, d->userArea.getHeight() - 60); }

        juce::File data = Player::defaultDataDir();
        if (const auto dir = value ("--data", {}); dir.isNotEmpty()) data = juce::File::getCurrentWorkingDirectory().getChildFile (dir);
        else if (shot) data = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("canyon-shot");
        if (shot && ! args.contains ("--data")) data.deleteRecursively();

        // The log: what the command-line Canyon prints as it goes (a take, a mute, a module coming in, what is passing
        // to and from the Grid) is written here and nowhere else. Setup > Show the log finds it.
        {
            logFile = data.getChildFile ("echot8pe.log");
           #if JUCE_MAC
            if (! shot && ! args.contains ("--data")) logFile = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Logs/EchoT8pe/EchoT8pe.log");
           #endif
            logFile.getParentDirectory().createDirectory();
            log = std::make_unique<juce::FileLogger> (logFile, juce::String (kAppTitle), 512 * 1024);       // (what is older than the last half megabyte goes)
            juce::Logger::setCurrentLogger (log.get());     // (what JUCE itself has to say, its MIDI errors among it, lands here too)
        }

        // what was left as it was last time: the look, the eye, the outline's lines, the window, the sound card, the
        // lights' offset (a picture or a check starts from nothing, and leaves nothing)
        std::unique_ptr<juce::XmlElement> card;
        if (! shot)
        {
            juce::PropertiesFile::Options o;
            o.millisecondsBeforeSaving = 1500;
            data.createDirectory();
            kept = std::make_unique<juce::PropertiesFile> (data.getChildFile ("app.settings"), o);
            card = kept->getXmlValue ("soundCard");
            player.lightOffsetMs = juce::jlimit (-300.0, 300.0, kept->getDoubleValue ("lightOffsetMs", 0.0));
            if (kept->getBoolValue ("startAfresh", false))
            {
                // asked for from the Session menu last time: the session as it stood is moved into a folder of its own
                // beside the others (moving its files back up returns to it), and this one begins from the starter sounds
                kept->setValue ("startAfresh", false);
                kept->saveIfNeeded();
                const std::string aside = samples::setAside (data.getFullPathName().toStdString(), Recorder::stamp());
                afresh = true;
                asideSaid = aside.empty() ? juce::String ("a fresh start") : "a fresh start; the last session is set aside in " + juce::String (juce::CharPointer_UTF8 (aside.c_str()));
            }
        }

        player.onLog = [this] (const juce::String& line) { write (line); };
        player.onLine = [this] (const juce::String& line) { if (window != nullptr) window->desk->say (line); };
        const juce::String problem = player.start (data, ! shot, shot || afresh, card.get());
        window = std::make_unique<MainWindow> (player, w, h);
        auto& desk = *window->desk;
        window->theMenus()->showLog = [this] { logFile.revealToUser(); };
        if (kept != nullptr)
        {
            window->theMenus()->startAfresh = [this] { return kept != nullptr && kept->getBoolValue ("startAfresh", false); };
            window->theMenus()->setStartAfresh = [this] (bool on) { if (kept != nullptr) { kept->setValue ("startAfresh", on); kept->saveIfNeeded(); } };
            desk.setLines ((float) kept->getDoubleValue ("lineWeight", Desk::kLineWeight), (float) kept->getDoubleValue ("lineGlow", Desk::kLineGlow));
            desk.setLook (kept->getIntValue ("look", 0));
            desk.setView (kept->getIntValue ("view", 1));
            if (const auto state = kept->getValue ("window"); state.isNotEmpty()) window->restoreWindowStateFromString (state);
        }
        if (args.contains ("--lines")) desk.setLines (value ("--lines", "1,1").upToFirstOccurrenceOf (",", false, false).getFloatValue(), value ("--lines", "1,1").fromFirstOccurrenceOf (",", false, false).getFloatValue());
        if (args.contains ("--look")) desk.setLook (value ("--look", "0").getIntValue());
        if (const auto v = value ("--view", {}); v.isNotEmpty()) desk.setView (v == "top" ? 0 : v == "hero" ? 2 : 1);

        if (shot)
        {
            if (const double secs = value ("--play", "0").getDoubleValue(); secs > 0.0)
            {
                player.press (BTN_STRIKE, true); player.press (BTN_STRIKE, false);
                player.runFor (secs);
            }
            else player.runFor (0.3);
            waitedMs = 0;
            picturing = true;
            startTimer (100);
            return;
        }
        if (problem.isNotEmpty()) window->desk->say ("sound card: " + problem);
        else window->desk->say (player.deviceLine() + "   |   " + player.gridLine() + "   |   " + (asideSaid.isNotEmpty() ? asideSaid : player.sessionLine()));
        write ("sound: " + (problem.isNotEmpty() ? problem : player.deviceLine()));
        write ("session: " + (asideSaid.isNotEmpty() ? asideSaid : player.sessionLine()));
        startTimer (2000);
    }

    // a line into the log, with the time of day (any thread)
    void write (const juce::String& line)
    {
        if (log == nullptr) return;
        const auto t = juce::Time::getCurrentTime();
        log->logMessage (t.formatted ("%H:%M:%S.") + juce::String (t.getMilliseconds()).paddedLeft ('0', 3) + "  " + line);
    }

    // what is to be as it was, next time (written only when something in it has changed)
    void remember()
    {
        if (kept == nullptr || window == nullptr) return;
        const auto& desk = *window->desk;
        kept->setValue ("look", desk.look());
        kept->setValue ("view", desk.view());
        kept->setValue ("lineWeight", (double) desk.lineWeight());
        kept->setValue ("lineGlow", (double) desk.lineGlow());
        kept->setValue ("lightOffsetMs", player.lightOffsetMs.load());
        kept->setValue ("window", window->getWindowStateAsString());
        if (const auto card = player.devices.createStateXml()) kept->setValue ("soundCard", card.get());
    }


    // --shot: once the stage is drawing, take its picture and go
    void timerCallback() override
    {
        if (! picturing)
        {
            remember();
            if (! lookedForAnother)
            {
                // Is another one playing? (the command-line Canyon in a terminal, or this app as it was before its name)
                lookedForAnother = true;
                if (const auto other = Player::otherCanyon(); other.isNotEmpty())
                {
                    const juce::String line = other + " is running too: quit it. Two of them answer the same Grid, and take the modules from each other.";
                    write (line);
                    if (window != nullptr) window->desk->say (line);
                }
            }
            return;
        }
        waitedMs += 100;
        auto& desk = *window->desk;
        if (desk.stageFailed()) { std::fprintf (stderr, "the 3D stage could not start: %s\n", desk.stageSays().toRawUTF8()); setApplicationReturnValue (2); stopTimer(); quit(); return; }
        if (waitedMs < 1500) return;
        stopTimer();
        if (checking) { setApplicationReturnValue (runChecks() == 0 ? 0 : 1); quit(); return; }
        const juce::Image img = desk.shot (60000);
        if (img.isValid())
        {
            juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (shotPath);
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat png;
            if (os.openedOk() && png.writeImageToStream (img, os)) std::printf ("wrote %s (%d x %d)\n", out.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
            else { std::fprintf (stderr, "could not write %s\n", out.getFullPathName().toRawUTF8()); setApplicationReturnValue (1); }
        }
        else { std::fprintf (stderr, "the stage drew nothing in a minute\n"); setApplicationReturnValue (2); }
        quit();
    }

    // ---- --check
    int runChecks()
    {
        int checks = 0, fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { ++checks; if (! ok) { ++fails; std::printf ("  FAIL: %s\n", what.toRawUTF8()); std::fflush (stdout); } };
        auto stage = [] (const char* what) { std::printf ("%s\n", what); std::fflush (stdout); };
        stage ("the app's checks: the stage");
        // (Nothing here turns the message loop while it waits: it sleeps, and runs the engine by hand. On Linux a quit
        // asked for after a callback has turned the loop itself is taken and then never acted on.)
        auto wait = [] (int ms) { juce::Thread::sleep (ms); };
        auto& desk = *window->desk;
        auto& e = player.engine;
        auto id = [&] (const char* name) { for (const auto& c : player.surface) if (c.name == name && c.kind != K_PUSH) return c.id; return -1; };
        const juce::Image first = desk.shot (60000);
        check (first.isValid(), "the stage drew nothing");
        if (! first.isValid()) return 1;

        // the case is the same margin larger than its six modules on all four sides, and they stand a little apart
        {
            using sf0::Stage;
            const auto a = desk.moduleBox (0), b = desk.moduleBox (1), c = desk.moduleBox (2), d = desk.moduleBox (3), f = desk.moduleBox (5);
            const float left = a.getX() - Stage::kEdgeX, right = (Stage::kW - Stage::kEdgeX) - c.getRight(), back = a.getY() - Stage::kEdgeTop, front = (Stage::kH - Stage::kEdgeBottom) - f.getBottom();
            const float across = b.getX() - a.getRight(), down = d.getY() - a.getBottom();
            check (std::abs (left - right) < 0.01f && std::abs (left - back) < 0.01f && std::abs (left - front) < 0.01f && left > 10.0f,
                   "the margin round the modules is not even: left " + juce::String (left) + ", right " + juce::String (right) + ", back " + juce::String (back) + ", front " + juce::String (front));
            check (std::abs (across - down) < 0.01f && across > 6.0f && across < left && std::abs (c.getX() - b.getRight() - across) < 0.01f,
                   "the modules do not stand evenly apart (" + juce::String (across) + " across, " + juce::String (down) + " down)");
            check (std::abs (a.getWidth() - a.getHeight()) < 0.01f, "a module is not square");
        }

        // every control is found under the pointer where it is drawn, in each view
        stage ("every control under the pointer, in each view");
        juce::Image views[3];
        for (int view = 0; view < 3; ++view)
        {
            desk.setView (view);
            views[view] = desk.shot (60000);
            int lost = 0;
            juce::String which;
            for (const auto& sp : desk.spots()) { const auto p = desk.pointOf (sp.name); if (desk.nameAt (p) != sp.name) { ++lost; if (which.isEmpty()) which = sp.name + " (found: " + desk.nameAt (p) + ")"; } }
            check (lost == 0, juce::String (lost) + " controls are not found under the pointer where they are drawn in view " + juce::String (view) + ", the first " + which);
        }
        // ...and the three views are three: from straight above the case is as wide at the back as at the front, from
        // the player's seat it is narrower at the back, and from the hero's corner it is not the same either side
        {
            auto edges = [] (const juce::Image& img, float down, int& left, int& right)
            {
                // where the case begins and ends along one row of the picture (anything brighter than the dark round it)
                const int y = (int) ((float) img.getHeight() * down);
                left = -1; right = -1;
                for (int x = 0; x < img.getWidth(); ++x)
                    if (img.getPixelAt (x, y).getBrightness() > 0.16f) { if (left < 0) left = x; right = x; }
            };
            int l0, r0, l1, r1;
            bool three = views[0].isValid() && views[1].isValid() && views[2].isValid();
            if (three)
            {
                edges (views[0], 0.30f, l0, r0); edges (views[0], 0.70f, l1, r1);
                const int topBack = r0 - l0, topFront = r1 - l1;
                check (l0 >= 0 && l1 >= 0 && std::abs (topBack - topFront) < views[0].getWidth() / 60, "TOP is not from straight above: the case is " + juce::String (topBack) + " wide at the back and " + juce::String (topFront) + " at the front");
                edges (views[1], 0.30f, l0, r0); edges (views[1], 0.70f, l1, r1);
                check (l0 >= 0 && l1 >= 0 && (r1 - l1) - (r0 - l0) > views[1].getWidth() / 40, "PLAYER is not from the player's seat: the case is " + juce::String (r0 - l0) + " wide at the back and " + juce::String (r1 - l1) + " at the front");
                edges (views[2], 0.5f, l0, r0);
                const int mid = views[2].getWidth() / 2;
                check (l0 >= 0 && std::abs ((mid - l0) - (r0 - mid)) > views[2].getWidth() / 60 || l0 < 0, "HERO is seen square on");
                long diff = 0; int n = 0;
                for (int y = 0; y < views[1].getHeight(); y += 9) for (int x = 0; x < views[1].getWidth(); x += 9)
                { diff += std::abs ((int) views[1].getPixelAt (x, y).getRed() - (int) views[2].getPixelAt (x, y).getRed()); ++n; }
                check (n > 0 && diff / n > 6, "PLAYER and HERO are the same picture");
            }
            else check (false, "a view drew nothing");
        }
        desk.setView (1);
        desk.shot (60000);

        // a hand on the screen
        stage ("a hand on the screen");
        auto run = [&] { player.runFor (0.15); desk.refresh(); };
        const float ring = e.param (id ("BED RING"));
        desk.hand (desk.pointOf ("BED RING"), desk.pointOf ("BED RING") + juce::Point<float> (0.0f, -40.0f)); run();
        check (e.param (id ("BED RING")) > ring + 0.05f, "dragging up on BED RING did not raise it (" + juce::String (ring) + " to " + juce::String (e.param (id ("BED RING"))) + ")");
        check (player.host.selected (1) == BED, "a hand on one of BED's knobs did not make BED the voice its side shows");
        const int when = e.steppedIndex (id ("KNOCK WHEN"));
        desk.hand (desk.pointOf ("KNOCK WHEN"), desk.pointOf ("KNOCK WHEN") + juce::Point<float> (0.0f, 17.0f)); run();
        check (e.steppedIndex (id ("KNOCK WHEN")) == when - 3, "dragging down three detents on KNOCK WHEN did not step it down three (" + juce::String (when) + " to " + juce::String (e.steppedIndex (id ("KNOCK WHEN"))) + ")");
        desk.hand (desk.pointOf ("ENERGY"), desk.pointOf ("ENERGY", 1.0f)); run();
        check (e.param (id ("ENERGY")) > 0.97f, "dragging ENERGY's cap to the top did not take it there (" + juce::String (e.param (id ("ENERGY"))) + ")");
        desk.hand (desk.pointOf ("ENERGY"), desk.pointOf ("ENERGY", 0.25f)); run();
        check (std::abs (e.param (id ("ENERGY")) - 0.25f) < 0.03f, "dragging ENERGY's cap to a quarter did not take it there (" + juce::String (e.param (id ("ENERGY"))) + ")");
        const float gear = e.param (id ("GEAR"));
        desk.hand (desk.pointOf ("GEAR"), desk.pointOf ("GEAR") + juce::Point<float> (0.0f, -44.0f)); run();
        check (e.param (id ("GEAR")) > gear + 0.1f, "dragging up on the GEAR pot did not raise it");
        check (! e.started(), "time was running before STRIKE");
        desk.hand (desk.pointOf ("STRIKE"), desk.pointOf ("STRIKE")); run();
        check (e.started(), "a press on STRIKE did not start time");
        desk.hand (desk.pointOf ("RISE"), desk.pointOf ("RISE")); run();
        check (e.degree() == 1, "a press on RISE did not walk the chord up");
        desk.hand (desk.pointOf ("FALL"), desk.pointOf ("FALL")); run();
        check (e.degree() == 0, "a press on FALL did not walk it back");
        desk.hand (desk.pointOf ("SNAP PRESENCE"), desk.pointOf ("SNAP PRESENCE")); run();
        check (e.muted (SNAP), "a click on SNAP PRESENCE did not mute SNAP");
        desk.hand (desk.pointOf ("SNAP PRESENCE"), desk.pointOf ("SNAP PRESENCE")); run();
        check (! e.muted (SNAP), "a second click did not bring SNAP back");

        // a set: three files in a folder, laid on while it plays; then the eight tapes saved as a set
        stage ("a set laid on, and the tapes saved as one");
        const juce::File tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("canyon-check-sets");
        tmp.deleteRecursively();
        const juce::File set = tmp.getChildFile ("three sounds");
        set.createDirectory();
        {
            // (one low, one in the middle, one high: the colours of their tapes are checked further on)
            std::vector<float> tone ((size_t) 48000);
            static const double hz[3] = { 60.0, 800.0, 6000.0 };
            for (int k = 0; k < 3; ++k)
            {
                for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.4f * (float) std::sin (6.283185307 * hz[k] * (double) i / 48000.0) * (i < 40000 ? 1.0f : 0.0f);
                static const char* names[3] = { "ground thump.wav", "02 anything.wav", "a line take.wav" };
                writeWavFloat (set.getChildFile (names[k]).getFullPathName().toStdString(), tone.data(), tone.size(), 1, 48000);
            }
            // ...and noise with as much in every octave of the hearing range as in the next (pink, nothing under 20 Hz): all three at once
            juce::Random rnd (7);
            double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, lp = 0;
            for (size_t i = 0; i < tone.size(); ++i)
            {
                const double w = rnd.nextDouble() * 2.0 - 1.0;
                b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520;
                b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
                const double pink = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
                b6 = w * 0.115926;
                lp += 0.0026 * (pink - lp);
                tone[i] = (float) (0.08 * (pink - lp));
            }
            writeWavFloat (set.getChildFile ("haze pink.wav").getFullPathName().toStdString(), tone.data(), tone.size(), 1, 48000);
        }
        const void* was[kVoices];
        for (int v = 0; v < kVoices; ++v) was[v] = e.voiceTape (v);
        player.loadSetFrom (set);
        for (int i = 0; i < 100 && e.voiceTape (GROUND) == was[GROUND]; ++i) { wait (60); player.runFor (0.05); }
        wait (200); player.runFor (0.2);
        int changed = 0;
        for (int v = 0; v < kVoices; ++v) changed += e.voiceTape (v) != was[v] ? 1 : 0;
        check (changed == 4 && e.voiceTape (GROUND) != was[GROUND] && e.voiceTape (LINE) != was[LINE] && e.voiceTape (HAZE) != was[HAZE], "a set of four files did not lay four tapes on, GROUND's, LINE's and HAZE's by name (" + juce::String (changed) + " strips changed)");
        // a sound file let go over a voice's strip of tape goes on that voice; two let go over a knob of DEEP's go on DEEP and BED
        {
            juce::Point<float> strip;
            desk.tapeColourAt (SNAP, 0.5f, &strip);
            check (desk.voiceAt (strip) == SNAP && desk.voiceAt (desk.pointOf ("DEEP RING")) == DEEP && desk.voiceAt (desk.pointOf ("ENERGY")) < 0,
                   "the voice under the pointer is not found (SNAP's strip: " + juce::String (desk.voiceAt (strip)) + ", DEEP RING: " + juce::String (desk.voiceAt (desk.pointOf ("DEEP RING"))) + ")");
            const void* snapWas = e.voiceTape (SNAP);
            const void* deepWas = e.voiceTape (DEEP);
            const void* bedWas = e.voiceTape (BED);
            const void* hazeWas = e.voiceTape (HAZE);
            desk.filesDropped ({ set.getChildFile ("a line take.wav").getFullPathName() }, (int) strip.x, (int) strip.y);
            for (int i = 0; i < 100 && e.voiceTape (SNAP) == snapWas; ++i) { wait (40); player.runFor (0.05); }
            check (e.voiceTape (SNAP) != snapWas, "a sound let go over SNAP's strip did not go onto it");
            const auto knob = desk.pointOf ("DEEP RING");
            desk.filesDropped ({ set.getChildFile ("ground thump.wav").getFullPathName(), set.getChildFile ("02 anything.wav").getFullPathName() }, (int) knob.x, (int) knob.y);
            for (int i = 0; i < 100 && (e.voiceTape (DEEP) == deepWas || e.voiceTape (BED) == bedWas); ++i) { wait (40); player.runFor (0.05); }
            check (e.voiceTape (DEEP) != deepWas && e.voiceTape (BED) != bedWas && e.voiceTape (HAZE) == hazeWas, "two sounds let go over one of DEEP's knobs did not go onto DEEP and BED alone");
            const auto nowhere = desk.pointOf ("ENERGY");
            const void* groundWas = e.voiceTape (GROUND);
            desk.filesDropped ({ set.getChildFile ("ground thump.wav").getFullPathName() }, (int) nowhere.x, (int) nowhere.y);
            wait (200); player.runFor (0.2);
            check (e.voiceTape (GROUND) == groundWas, "a sound let go where no voice is was laid on all the same");
            desk.refresh();
            const juce::Colour c = desk.tapeColourAt (SNAP, 0.2f);
            check (c.getBlue() > c.getRed() + 90 && c.getBlue() > c.getGreen() + 60, "SNAP's strip does not show the high tone that was let go on it: " + c.toDisplayString (false));
        }
        const juce::File saved = tmp.getChildFile ("saved");
        player.saveSetTo (saved);
        for (int i = 0; i < 100 && saved.findChildFiles (juce::File::findFiles, false, "*.wav").size() < kVoices; ++i) wait (60);
        check (saved.findChildFiles (juce::File::findFiles, false, "*.wav").size() == kVoices && saved.getChildFile ("7 line.wav").getSize() > 20000, "saving the tapes as a set did not write eight files");

        // what is on a tape is its colour: lows red, the middle green, highs blue
        const int toned[3] = { GROUND, KNOCK, LINE };
        auto leads = [] (juce::Colour c, int which, int by)
        {
            const int v[3] = { c.getRed(), c.getGreen(), c.getBlue() };
            return v[which] > v[(which + 1) % 3] + by && v[which] > v[(which + 2) % 3] + by;
        };
        desk.refresh();
        for (int k = 0; k < 3; ++k)
        {
            const juce::Colour c = desk.tapeColourAt (toned[k], 0.2f);
            check (leads (c, k, 90), juce::String (k == 0 ? "a low" : k == 1 ? "a middle" : "a high") + " tone's tape is not " + (k == 0 ? "red" : k == 1 ? "green" : "blue") + ": " + c.toDisplayString (false));
        }
        {
            const juce::Colour c = desk.tapeColourAt (HAZE, 0.2f);
            const int lo = std::min ({ (int) c.getRed(), (int) c.getGreen(), (int) c.getBlue() }), hi = std::max ({ (int) c.getRed(), (int) c.getGreen(), (int) c.getBlue() });
            check (lo > 185 && hi - lo < 70, "pink noise, which has all three alike, is not near white on its tape: " + c.toDisplayString (false));
        }

        // the four looks draw, and are four pictures
        stage ("the four looks");
        juce::Image looks[4];
        for (int l = 0; l < 4; ++l)
        {
            desk.setLook (l);
            looks[l] = desk.shot (60000);
            if (const auto dir = pictures; dir.isNotEmpty() && looks[l].isValid())
            {
                const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (dir).getChildFile ("check-look-" + juce::String (l) + ".png");
                out.getParentDirectory().createDirectory(); out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat png;
                if (os.openedOk()) png.writeImageToStream (looks[l], os);
            }
            int lo = 255, hi = 0;
            if (looks[l].isValid())
                for (int y = 0; y < looks[l].getHeight(); y += 7) for (int x = 0; x < looks[l].getWidth(); x += 7) { const int b = (int) (looks[l].getPixelAt (x, y).getBrightness() * 255.0f); lo = std::min (lo, b); hi = std::max (hi, b); }
            check (looks[l].isValid() && hi - lo > 80, "look " + juce::String (l) + " is blank");
            // ...and in every one of them the tapes keep their colours
            for (int k = 0; k < 3 && looks[l].isValid(); ++k)
            {
                Shown now;
                player.feed.latest (now);
                const float where = std::abs (now.cue[toned[k]] - 0.2f) < 0.08f ? 0.32f : 0.2f;      // (not under the head)
                juce::Point<float> at;
                desk.tapeColourAt (toned[k], where, &at);
                const float sx = (float) looks[l].getWidth() / (float) desk.getWidth(), sy = (float) looks[l].getHeight() / (float) desk.getHeight();
                int sum[3] = { 0, 0, 0 };
                for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx)
                {
                    const auto px = looks[l].getPixelAt (juce::jlimit (0, looks[l].getWidth() - 1, (int) (at.x * sx) + dx), juce::jlimit (0, looks[l].getHeight() - 1, (int) (at.y * sy) + dy));
                    sum[0] += px.getRed(); sum[1] += px.getGreen(); sum[2] += px.getBlue();
                }
                const juce::Colour seen ((juce::uint8) (sum[0] / 25), (juce::uint8) (sum[1] / 25), (juce::uint8) (sum[2] / 25));
                check (leads (seen, k, 25), "in look " + juce::String (l) + " the " + (k == 0 ? "low" : k == 1 ? "middle" : "high") + " tone's tape is not seen in its colour: " + seen.toDisplayString (false));
            }
        }
        auto ground = [&] (int l) { return looks[l].isValid() ? looks[l].getPixelAt (8, 8) : juce::Colours::transparentBlack; };
        check (ground (1).getBrightness() < 0.1f && ground (2).getBrightness() < 0.1f && ground (3).getBrightness() > 0.8f, "the outline looks are not on black, black and paper");
        desk.setLook (0);

        // the name plate: on the case's front, at its left, and the name is read on it in every look
        stage ("the name plate");
        {
            // How much of a band across the middle of its face is letter: light on dark in the lit look and the two
            // dark outlines, dark on paper in the day one. (along: 0 to 1 is the plate; past 1 is the case beside it.)
            auto letters = [&] (const juce::Image& im, bool paper, float from, float to)
            {
                if (! im.isValid()) return -1.0f;
                const float sx = (float) im.getWidth() / (float) desk.getWidth(), sy = (float) im.getHeight() / (float) desk.getHeight();
                int n = 0, lettered = 0;
                for (float down : { 0.36f, 0.43f, 0.50f, 0.57f, 0.64f })
                    for (int i = 0; i < 200; ++i)
                    {
                        const auto p = desk.namePlatePoint (from + (to - from) * ((float) i + 0.5f) / 200.0f, down);
                        const float b = im.getPixelAt (juce::jlimit (0, im.getWidth() - 1, (int) (p.x * sx)), juce::jlimit (0, im.getHeight() - 1, (int) (p.y * sy))).getBrightness();
                        ++n; lettered += (paper ? b < 0.5f : b > 0.45f) ? 1 : 0;
                    }
                return (float) lettered / (float) n;
            };
            const auto plate = desk.namePlate();
            check (plate.getX() >= desk.moduleBox (0).getX() - 0.01f && plate.getRight() < desk.moduleBox (0).getCentreX() && plate.getY() > 8.0f && plate.getBottom() < sf0::Parts::kCase * 0.62f,
                   "the name plate is not at the left of the case's front, in its upper half: " + plate.toString());
            for (int l = 0; l < 4; ++l)
            {
                const float on = letters (looks[l], l == 3, 0.04f, 0.96f), beside = letters (looks[l], l == 3, 1.25f, 2.20f);
                check (on > 0.10f && on < 0.60f, "in look " + juce::String (l) + " the name is not read on its plate (" + juce::String (on * 100.0f, 1) + "% of a band across it is letter)");
                check (beside >= 0.0f && beside < 0.01f, "in look " + juce::String (l) + " the case beside the name plate is lettered too (" + juce::String (beside * 100.0f, 1) + "%)");
            }
            // (from the player's seat its face is tall enough on the window to be read: the case's front is seen aslant)
            const float tall = std::abs (desk.namePlatePoint (0.5f, 1.0f).y - desk.namePlatePoint (0.5f, 0.0f).y) * 1728.0f / (float) desk.getWidth();
            check (tall > 12.0f, "from the player's seat the name plate's face is only " + juce::String (tall, 1) + " points tall on a window 1728 wide");
            // from the hero's corner it is read as well. (From straight above the case's front is seen edge on, and so is the plate.)
            desk.setView (2);
            const juce::Image hero = desk.shot (60000);
            const float h = letters (hero, false, 0.04f, 0.96f);
            check (h > 0.10f && h < 0.60f, "from the hero's corner the name is not read on its plate (" + juce::String (h * 100.0f, 1) + "%)");
            desk.setView (1);
            desk.shot (60000);
        }

        // What a hand on a control brings about is written in the log, and not at the foot of the window. Only what
        // was asked for at the screen is answered there, and a module that needs a hand (the wrong profile on it).
        // A knob turned on the screen, or on the Grid: a box with its value over it for a moment, as SF-000's; and
        // the sign at the head of the window while the session is recorded
        stage ("the value boxes");
        {
            wait (1400); desk.refresh();
            check (desk.boxesUp() == 0, "a value box is up with no hand on anything (" + juce::String (desk.boxesUp()) + ")");
            desk.hand (desk.pointOf ("GROUND RETURN"), desk.pointOf ("GROUND RETURN").translated (0.0f, -60.0f)); run();
            check (desk.boxesUp() == 1, "a knob turned on the screen has no value box over it (" + juce::String (desk.boxesUp()) + ")");
            player.moved (globalParamId (GP_ENERGY));            // (as the Grid's ENERGY fader would)
            desk.refresh();
            check (desk.boxesUp() == 2, "a fader moved from the Grid has no value box over it");
            desk.pretendRecording (134.0);
            for (int i = 0; i < 6; ++i) { wait (60); desk.refresh(); }      // (a box comes up over a few frames)
            const juce::Image both = desk.shot (60000);
            if (const auto dir = pictures; dir.isNotEmpty() && both.isValid())
            {
                juce::File (dir).createDirectory();
                juce::PNGImageFormat png;
                juce::FileOutputStream os (juce::File (dir).getChildFile ("check-boxes.png"));
                if (os.openedOk()) { os.setPosition (0); os.truncate(); png.writeImageToStream (both, os); }
            }
            desk.pretendRecording (-1.0);
            wait (1400); desk.refresh();
            check (desk.boxesUp() == 0, "the value boxes did not go a moment after the hands left (" + juce::String (desk.boxesUp()) + ")");
        }

        stage ("what is said, and where");
        {
            auto logged = [this] { return logFile.loadFileAsString(); };
            player.passOn();            // (whatever the checks before this one brought about)
            const int before = logged().length();
            desk.say ({});
            desk.hand (desk.pointOf ("SNAP PRESENCE"), desk.pointOf ("SNAP PRESENCE")); run();      // SNAP silent
            desk.hand (desk.pointOf ("SNAP PRESENCE"), desk.pointOf ("SNAP PRESENCE")); run();      // ...and back
            desk.hand (desk.pointOf ("RISE"), desk.pointOf ("RISE")); run();                        // a chord
            desk.hand (desk.pointOf ("STRIKE"), desk.pointOf ("STRIKE")); run();                    // this is the one
            player.passOn();
            const juce::String notes = logged().substring (before);
            check (desk.foot().isEmpty(), "a hand on the controls put a line at the foot of the window: " + desk.foot());
            check (notes.contains ("SNAP silent") && notes.contains ("SNAP back") && notes.contains ("chord:") && (notes.contains ("this is the one") || notes.contains ("the pulse is running")),
                   "what the hand brought about is not all in the log: " + notes.replace ("\n", " | "));

            // a module comes in on the right profile: the log has it, the foot of the window does not; and it is counted
            std::vector<grid::Host::Bytes> toGrid;
            player.gridTap = [&toGrid] (const grid::Host::Bytes& b) { toGrid.push_back (b); };
            auto speak = [&] (const grid::Host::Bytes& b) { player.fromGrid (juce::MidiMessage (b.data(), (int) b.size())); };
            auto hearAll = [&] (grid::Imagined& m)
            {
                // (what the player has said since last asked goes to the module; what it says back, to the player)
                player.runFor (0.05);
                std::vector<grid::Host::Bytes> said, back;
                said.swap (toGrid);
                for (const auto& b : said) m.hear (b, back);
                for (const auto& b : back) speak (b);
            };
            grid::Imagined left;
            left.at (3);
            speak (left.hello());
            hearAll (left);
            wait (450);                 // (the player says who has come in a little after they have: it waits for the rest)
            for (int i = 0; i < 3; ++i) { speak (left.beat()); hearAll (left); }
            player.passOn();
            const juce::String joined = logged().substring (before);
            check (left.admitted && player.modulesIn() == 1, "a module on the right profile was not let in (" + juce::String (player.modulesIn()) + " in)");
            check (joined.contains ("left EN16") && joined.contains ("come in") && desk.foot().isEmpty(), "a module coming in is not in the log, or is at the foot of the window: " + desk.foot());
            const juce::String count = player.countNow();
            check (count.contains ("modules in: 1 of 6") && count.contains ("welcomes") && ! count.contains ("hellos 0.0") && left.acks >= 2,
                   "what passed to and from the Grid is not counted: " + count);
            // ...and one with a profile of another revision: that needs a hand, and is said at the foot of the window
            grid::Imagined stale;
            stale.at (5);
            stale.revision = grid::kProfileRevision + 1;
            speak (stale.hello());
            hearAll (stale);
            player.passOn();
            check (stale.rejects == 1 && desk.foot().contains ("right EN16") && desk.foot().containsIgnoreCase ("load the profiles") && ! desk.foot().contains ("this Canyon"),
                   "a module on a profile of another revision is not refused, or the foot of the window does not say what to do: " + desk.foot());
            player.gridTap = nullptr;
            desk.say ({});
        }

        // which MIDI port is the Grid: one, and the one that is there in both directions under one name
        {
            const juce::StringArray twinIns { "IAC Driver Bus 1", "Grid Twin to Instrument", "Intech Grid MIDI device", "Babyface Pro (72059915) Port 1" };
            const juce::StringArray twinOuts { "IAC Driver Bus 1", "Instrument to Grid Twin", "Intech Grid MIDI device", "Babyface Pro (72059915) Port 1" };
            const int in = Player::pickGridIn (twinIns, twinOuts);
            check (in == 2 && Player::pickGridOut (twinOuts, twinIns[in]) == 2, "with a module on a cable and a twin of the Grid both there, the module on the cable is not the one chosen");
            check (Player::pickGridIn ({ "Grid Twin to Instrument" }, { "Instrument to Grid Twin" }) == 0 && Player::pickGridOut ({ "Instrument to Grid Twin" }, "Grid Twin to Instrument") == 0,
                   "a Grid whose two directions have two names is not found");
            check (Player::pickGridIn ({ "IAC Driver Bus 1", "Babyface Pro" }, { "IAC Driver Bus 1" }) < 0 && Player::pickGridIn ({ "Grid", "Grid" }, { "Grid" }) == 0,
                   "no Grid is found where there is none, or one of two of a name is not chosen");
        }

        // the session is written when it stops
        stage ("stopping");
        const juce::File dataDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("canyon-shot");
        window = nullptr;
        player.stop();
        check (dataDir.getChildFile ("session.txt").existsAsFile(), "stopping did not write the session");
        std::printf ("%d checks, %d failed\n", checks, fails);
        std::fflush (stdout);
        return fails;
    }

    void shutdown() override
    {
        stopTimer();
        remember();
        if (kept != nullptr) kept->saveIfNeeded();
        window = nullptr;
        player.stop();
        write ("stopped");
        kept = nullptr;
        juce::Logger::setCurrentLogger (nullptr);
        log = nullptr;
    }
    void systemRequestedQuit() override { quit(); }

private:
    Player player;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<juce::PropertiesFile> kept;
    std::unique_ptr<juce::FileLogger> log;
    juce::File logFile;
    juce::String shotPath, pictures, asideSaid;
    int waitedMs = 0;
    bool checking = false, picturing = false, afresh = false, lookedForAnother = false;
};

} // namespace canyon

START_JUCE_APPLICATION (canyon::EchoT8peApp)
