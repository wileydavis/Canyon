#pragma once
// EchoT8pe, the app (the instrument the rest of this repository calls Canyon) - the player: the engine with a sound
// card, the Grid and a clock on it. It is the command-line Canyon's own engine, Grid host, feed, recorder and time
// map (../engine, ../app), driven through JUCE's audio and MIDI instead of miniaudio's and RtMidi's.
#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../engine/Engine.h"
#include "../engine/Reel.h"
#include "../app/Clock.h"
#include "../app/Feed.h"
#include "../app/GridHost.h"
#include "../app/Recorder.h"
#include "../app/Surface.h"
#include "../tools/Script.h"
#include "Sound.h"

namespace canyon {

class Player : private juce::AudioIODeviceCallback, private juce::MidiInputCallback, private juce::Timer
{
public:
    Engine engine;
    Feed feed;
    const std::vector<Control> surface = makeSurface();
    grid::Host host { surface };
    juce::AudioDeviceManager devices;

    // A line for the foot of the window: the answer to something the player did at the screen, or something that
    // needs doing. Called on the message thread. (It is written to the log as well.)
    std::function<void (const juce::String&)> onLine;
    // A line for the log alone: what the terminal Canyon prints as it goes (the engine's notes, the Grid host's
    // remarks, what is passing to and from the Grid). Nothing a hand on a control brings about is said anywhere
    // else. Called from any thread.
    std::function<void (const juce::String&)> onLog;

    Player() = default;
    ~Player() override { stop(); }

    static juce::File defaultDataDir()
    {
       #if JUCE_MAC
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Application Support/Canyon");
       #else
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".canyon");
       #endif
    }
    // Sets and recordings live in Music/EchoT8pe. (A Music/Canyon folder from before the name is used where it
    // is, as long as there is no Music/EchoT8pe: nothing of the player's is moved. Rename it and it is found.)
    static juce::File musicDir()
    {
        const juce::File music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        const juce::File now = music.getChildFile ("EchoT8pe"), before = music.getChildFile ("Canyon");
        return (! now.isDirectory() && before.isDirectory()) ? before : now;
    }
    static juce::File setsDir()      { return musicDir().getChildFile ("Sets"); }
    static juce::File sessionsDir()  { return musicDir().getChildFile ("Sessions"); }

    double sampleRate() const { return fs; }
    bool running() const { return started.load(); }
    juce::String deviceLine() const { return deviceSaid; }
    juce::String gridLine() const { return gridSaid; }
    int modulesIn() { return host.modulesIn(); }
    bool recording() const { return recorder.recording(); }

    // Start everything. withSound false: no sound card is opened and the engine is run by hand (the checks: runFor).
    // card: the sound card as it was chosen last time (AudioDeviceManager's own record), or nothing.
    // Returns an empty string, or what went wrong with the sound card (the app still runs, silent).
    juce::String start (const juce::File& dataDir, bool withSound, bool fresh, const juce::XmlElement* card = nullptr)
    {
        data = dataDir;
        data.createDirectory();
        juce::String problem;
        if (withSound)
        {
            // 48 kHz and a small buffer if the card will have them; its first input, its first two outputs
            juce::AudioDeviceManager::AudioDeviceSetup want;
            want.sampleRate = 48000.0;
            want.bufferSize = 128;
            problem = devices.initialise (1, 2, card, true, {}, &want);
            // (the Babyface, if it is there and something else was chosen by default; a card chosen by hand last time stands)
            if (auto* type = card == nullptr ? devices.getCurrentDeviceTypeObject() : nullptr)
            {
                const auto outs = type->getDeviceNames (false);
                for (const auto& n : outs)
                    if (n.containsIgnoreCase ("Babyface") && (devices.getCurrentAudioDevice() == nullptr || ! devices.getCurrentAudioDevice()->getName().containsIgnoreCase ("Babyface")))
                    {
                        auto setup = devices.getAudioDeviceSetup();
                        setup.outputDeviceName = n;
                        if (type->getDeviceNames (true).contains (n)) setup.inputDeviceName = n;
                        setup.sampleRate = 48000.0; setup.bufferSize = 128;
                        setup.useDefaultInputChannels = true; setup.useDefaultOutputChannels = true;
                        devices.setAudioDeviceSetup (setup, true);
                        break;
                    }
            }
            if (auto* d = devices.getCurrentAudioDevice()) fs = d->getCurrentSampleRate();
        }
        if (fs < 8000.0) fs = 48000.0;
        engine.setSynchronous (! withSound);
        engine.prepare (fs, data.getFullPathName().toStdString());
        engine.setMasterTrim (2.0f);
        {
            // the starter sounds first; then, unless told to begin afresh, where the last session stopped
            std::vector<float> buf;
            for (int v = 0; v < kVoices; ++v) { makeStarterTape (v, fs, buf); engine.setTapeFromAudio (v, buf.data(), buf.size(), fs, 120.0f); }
        }
        const bool had = ! fresh && engine.loadSession();
        sessionSaid = had ? "the last session, where you stopped" : "the starter sounds";
        timeMap.reset (fs);
        if (withSound) feed.start (&engine); else feed.attach (&engine);
        // (the engine takes control from one writer at a time, and here three threads write: the Grid's, the window's
        // and the timer's. Each takes ctlLock first, as the command-line Canyon's writers take theirs.)
        host.control = [this] (const ControlEvent& ev) { moved (ev); const std::lock_guard<std::mutex> g (ctlLock); engine.control (ev); };
        // (the host speaks from the Grid's own threads, with its lock held: what it says is kept, and read out by the timer)
        host.say = [this] (const std::string& s) { const std::lock_guard<std::mutex> g (heardLock); heardFromHost.push_back (juce::String (juce::CharPointer_UTF8 (s.c_str()))); };
        started = true;
        if (withSound)
        {
            devices.addAudioCallback (this);
            lastSnap = lastPorts = lastCount = lastBase = now();
            openGrid();
            gridStop = false;
            gridThread = std::thread ([this] { gridLoop(); });
            startTimerHz (20);
        }
        describeDevice();
        return problem;
    }

    void stop()
    {
        if (! started.exchange (false)) return;
        stopTimer();
        // (sounds still being laid on, or tapes still being written out as a set: they are let finish first, while
        // the engine is still running to take them)
        for (int i = 0; i < 800 && busy.load() > 0; ++i) juce::Thread::sleep (10);
        if (recorder.recording()) { recorder.stop(); const std::lock_guard<std::mutex> g (ctlLock); engine.sessionRecording (false); }
        if (gridThread.joinable())
        {
            host.end();
            gridStop = true;
            gridThread.join();
            std::vector<grid::Host::Bytes> out;
            host.service (now(), nullptr, out);
            sendToGrid (out);
        }
        closeGrid();
        devices.removeAudioCallback (this);
        devices.closeAudioDevice();
        feed.stop();
        engine.saveSession();                       // (the sound has stopped: where it stopped is written, tapes and knobs)
    }

    // ---- the hand on the screen: the same events a module would send
    // When a knob or fader was last moved, by a hand on the Grid or on the screen (seconds, now()'s clock; 0: never).
    // The desk shows a box with its value over each of the last few moved.
    // the session on tape: whether it is being recorded, and for how long (seconds)
    double recordedSeconds() const { return recorder.seconds(); }

    double movedAt (int paramId) const { return paramId >= 0 && paramId < kNumParams ? movedAt_[(size_t) paramId].load() : 0.0; }
    void moved (int paramId) { if (paramId >= 0 && paramId < kNumParams) movedAt_[(size_t) paramId].store (now()); }

    void turn (int paramId, float detents)
    {
        moved (paramId);
        const std::lock_guard<std::mutex> g (ctlLock);
        if (Engine::paramIsStepped (paramId)) { const int n = (int) std::lround (std::abs (detents)); for (int i = 0; i < n; ++i) engine.encoderTicks (paramId, detents > 0 ? 1.0f : -1.0f, now()); }
        else engine.encoderTicks (paramId, detents * 127.0f / 80.0f, now());
    }
    void push (int paramId, bool down)   { const std::lock_guard<std::mutex> g (ctlLock); engine.encoderPush (paramId, down, now()); }
    void move (int paramId, float v01)   { moved (paramId); const std::lock_guard<std::mutex> g (ctlLock); engine.setAbs (paramId, juce::jlimit (0.0f, 1.0f, v01), now()); }
    void press (int button, bool down)   { const std::lock_guard<std::mutex> g (ctlLock); engine.button (button, down, now()); }

    // ---- sets
    // Lay a folder's sounds on the strips, off the message thread; onLine says what went where.
    void loadSetFrom (const juce::File& dir)
    {
        if (! dir.isDirectory()) return;
        const std::string path = dir.getFullPathName().toStdString();
        const juce::String name = dir.getFileName();
        ++busy;
        std::thread ([this, path, name]
        {
            {
                const std::lock_guard<std::mutex> one (setLock);
                std::vector<std::string> lines;
                std::vector<int> bodies;
                const int n = loadSet (engine, path, fs, lines, true, &bodies);
                for (int v = 0; v < (int) bodies.size(); ++v)
                    if (bodies[(size_t) v] >= 0)
                    {
                        ControlEvent ev; ev.type = ControlEvent::Body; ev.id = (int16_t) v; ev.value = (float) bodies[(size_t) v];
                        const std::lock_guard<std::mutex> g (ctlLock); engine.control (ev);
                    }
                juce::String all = n > 0 ? "set \"" + name + "\": " + juce::String (n) + (n == 1 ? " strip" : " strips") + " laid on" : "set \"" + name + "\": no sound files found in it";
                for (const auto& l : lines) logged (juce::String (juce::CharPointer_UTF8 (l.c_str())));
                juce::MessageManager::callAsync ([this, all] { said (all); });
            }
            --busy;
        }).detach();
    }
    // Lay sound files on the strips one to a voice, the first on firstVoice and the rest on the voices after it.
    void loadFilesOnto (int firstVoice, const juce::Array<juce::File>& files)
    {
        std::vector<std::string> paths;
        for (const auto& f : files) if ((int) paths.size() < kVoices - firstVoice) paths.push_back (f.getFullPathName().toStdString());
        if (paths.empty() || firstVoice < 0) return;
        ++busy;
        std::thread ([this, paths, firstVoice]
        {
            {
                const std::lock_guard<std::mutex> one (setLock);
                juce::StringArray said_;
                int v = firstVoice;
                for (const auto& path : paths)
                {
                    std::string line;
                    const std::string why = loadOne (engine, v, path, fs, true, line);
                    if (why.empty()) { said_.add (juce::String (juce::CharPointer_UTF8 (line.c_str()))); ++v; }
                    else said_.add (juce::File (juce::String (juce::CharPointer_UTF8 (path.c_str()))).getFileName() + ": " + juce::String (why));
                }
                const juce::String all = said_.joinIntoString ("   |   ");
                juce::MessageManager::callAsync ([this, all] { said (all); });
            }
            --busy;
        }).detach();
    }
    void saveSetTo (const juce::File& dir)
    {
        const std::string path = dir.getFullPathName().toStdString();
        const juce::String name = dir.getFileName();
        ++busy;
        std::thread ([this, path, name]
        {
            {
                const std::lock_guard<std::mutex> one (setLock);
                std::vector<std::string> lines;
                const int n = saveSet (engine, path, fs, lines);
                juce::MessageManager::callAsync ([this, n, name] { said ("set \"" + name + "\" saved: " + juce::String (n) + (n == 1 ? " file" : " files")); });
            }
            --busy;
        }).detach();
    }

    // ---- the session on tape (PULSE held asks for it; so can the app)
    // atTheScreen: asked for from the window (its answer goes to the foot of it). Asked for by a hand on the Grid,
    // the Grid's own lights answer, and the line goes to the log; unless it could not be done.
    void toggleRecording (bool atTheScreen = true)
    {
        auto answer = [this, atTheScreen] (const juce::String& line) { if (atTheScreen) said (line); else logged (line); };
        if (recorder.recording())
        {
            const double secs = recorder.stop();
            { const std::lock_guard<std::mutex> g (ctlLock); engine.sessionRecording (false); }
            answer ("recording stopped: " + juce::String (secs, 1) + " s in " + sessionsDir().getFullPathName());
        }
        else
        {
            sessionsDir().createDirectory();
            std::string why;
            if (recorder.start (sessionsDir().getFullPathName().toStdString(), "echot8pe " + Recorder::stamp(), (int) std::lround (fs), &why))
            { { const std::lock_guard<std::mutex> g (ctlLock); engine.sessionRecording (true); } answer ("recording the session to " + sessionsDir().getFullPathName()); }
            else said ("cannot record: " + juce::String (juce::CharPointer_UTF8 (why.c_str())));
        }
    }

    // ---- for the checks: run the engine by hand (no sound card), serving the host as the grid thread would
    void runFor (double seconds)
    {
        float in[64] = { 0 }, l[64], r[64];
        long long left = (long long) (seconds * fs);
        while (left > 0)
        {
            const int n = (int) std::min<long long> (64, left);
            engine.process (in, l, r, n);
            samples += n; left -= n;
            if (samples % 256 < 64) { feed.pump(); std::vector<grid::Host::Bytes> out; Shown s; const bool have = feed.latest (s); host.service (now(), have ? &s : nullptr, out); sendToGrid (out); }
        }
        feed.pump();
    }

    double now() const { return juce::Time::getMillisecondCounterHiRes() * 0.001; }
    juce::String sessionLine() const { return sessionSaid; }
    // Which of these MIDI inputs is the Grid: the first with "Grid" in its name (else "Intech") that is there in both
    // directions under one name, as a module on a cable is; failing that, the first with the name at all. -1: none.
    static int pickGridIn (const juce::StringArray& ins, const juce::StringArray& outs)
    {
        for (int pass = 0; pass < 2; ++pass)
            for (const char* want : { "grid", "intech" })
                for (int i = 0; i < ins.size(); ++i)
                    if (ins[i].containsIgnoreCase (want) && (pass == 1 || outs.contains (ins[i]))) return i;
        return -1;
    }
    // ...and where it is answered: the output of the same name; failing that, the first with the name at all.
    static int pickGridOut (const juce::StringArray& outs, const juce::String& inName)
    {
        if (const int i = outs.indexOf (inName); i >= 0) return i;
        for (const char* want : { "grid", "intech" })
            for (int i = 0; i < outs.size(); ++i)
                if (outs[i].containsIgnoreCase (want)) return i;
        return -1;
    }

    // Open (again) the Grid: one MIDI input, and the one output that answers it. Called at the start, from Setup,
    // and when a Grid is plugged in. (One port each way, as the command-line Canyon opens. Every input that looked
    // like a Grid used to be opened: two that carry the same modules hand every frame over twice.)
    void openGrid()
    {
        closeGrid();
        const auto ins = juce::MidiInput::getAvailableDevices();
        const auto outs = juce::MidiOutput::getAvailableDevices();
        juce::StringArray inNames, outNames;
        portsTried.clear();
        for (const auto& d : ins) { inNames.add (d.name); portsTried += d.identifier + "\n"; }
        for (const auto& d : outs) outNames.add (d.name);
        logged ("MIDI in: " + (inNames.isEmpty() ? juce::String ("none") : inNames.joinIntoString (", ")) + "   |   MIDI out: " + (outNames.isEmpty() ? juce::String ("none") : outNames.joinIntoString (", ")));
        const int in = pickGridIn (inNames, outNames);
        if (in < 0) { gridSaid = "no Grid found (plug it in; or Setup > Find the Grid)"; logged (gridSaid); return; }
        if (auto opened = juce::MidiInput::openDevice (ins[in].identifier, this))
        {
            opened->start();
            midiIns.push_back (std::move (opened));
            gridInId = ins[in].identifier;
        }
        else { gridSaid = "Grid: " + ins[in].name + " is there but could not be opened"; logged (gridSaid); return; }
        const int out = pickGridOut (outNames, ins[in].name);
        if (out >= 0)
        {
            const std::lock_guard<std::mutex> g (outLock);
            gridOut = juce::MidiOutput::openDevice (outs[out].identifier);
        }
        gridSaid = "Grid: " + ins[in].name + (gridOut == nullptr ? juce::String (" (no way to answer it: no MIDI output of that name)")
                                              : out >= 0 && outs[out].name != ins[in].name ? " (answered on " + outs[out].name + ")" : juce::String());
        logged (gridSaid);
        if (started.load()) host.begin (now());
    }
    void closeGrid()
    {
        for (auto& in : midiIns) in->stop();
        midiIns.clear();
        gridInId.clear();
        const std::lock_guard<std::mutex> g (outLock);
        gridOut.reset();
    }

    // Is the command-line Canyon (or an app from before the name) running as well? Two of them answer the same
    // Grid, each taking the modules from the other every few seconds. Empty, or what was found. (Any thread.)
    static juce::String otherCanyon()
    {
        juce::StringArray found;
        for (const char* name : { "canyon", "Canyon" })
        {
            juce::ChildProcess look;
            if (look.start (juce::StringArray { "pgrep", "-x", name }, juce::ChildProcess::wantStdOut) && look.readAllProcessOutput().trim().isNotEmpty())
                found.add (juce::String (name) == "canyon" ? "the command-line Canyon" : "an older Canyon app");
        }
        return found.joinIntoString (" and ");
    }

private:
    // ---- sound
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        if (d == nullptr) return;
        // how long after a sample is made it is heard: the card's own figure, and the buffer it is made in
        latency = (double) (d->getOutputLatencyInSamples() + d->getCurrentBufferSizeSamples()) / std::max (1.0, d->getCurrentSampleRate());
        rateNow = d->getCurrentSampleRate();
        timeMap.reset (fs);
        juce::MessageManager::callAsync ([this] { describeDevice(); });
    }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&) override
    {
        timeMap.mark (samples, steadyNow());
        float mono[512], l[512], r[512];
        int done = 0;
        while (done < n)
        {
            const int m = std::min (512, n - done);
            if (numIn > 0 && in[0] != nullptr) std::memcpy (mono, in[0] + done, (size_t) m * sizeof (float)); else std::memset (mono, 0, (size_t) m * sizeof (float));
            engine.process (mono, l, r, m);
            recorder.push (l, r, m);
            if (numOut > 0 && out[0] != nullptr) std::memcpy (out[0] + done, l, (size_t) m * sizeof (float));
            if (numOut > 1 && out[1] != nullptr) std::memcpy (out[1] + done, r, (size_t) m * sizeof (float));
            done += m;
        }
        for (int c = 2; c < numOut; ++c) if (out[c] != nullptr) std::memset (out[c], 0, (size_t) n * sizeof (float));
        samples += n;
    }
    void describeDevice()
    {
        if (auto* d = devices.getCurrentAudioDevice())
        {
            deviceSaid = d->getName() + ", " + juce::String (d->getCurrentSampleRate() / 1000.0, 1) + " kHz, buffer " + juce::String (d->getCurrentBufferSizeSamples())
                       + " (" + juce::String (latency * 1000.0, 1) + " ms to the ear)";
            if (std::abs (d->getCurrentSampleRate() - fs) > 1.0)
                deviceSaid += ". EchoT8pe was started at " + juce::String (fs / 1000.0, 1) + " kHz: quit and open it again to play at the card's new rate";
        }
        else deviceSaid = "no sound card";
    }

    // ---- the Grid
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (m.isSysEx())
        {
            const auto* d = m.getRawData();
            const int n = m.getRawDataSize();
            if (n > 6 && d[1] == 0x7D && d[2] == 0x43 && d[3] == 0x59 && d[5] < 8) ++cameIn[d[5]];        // (Canyon's own frames, by kind)
            bytesIn += n;
            host.receive (d, (size_t) n, now());
        }
        else if (m.isController()) { ++cameIn[0]; bytesIn += 3; host.plain (m.getChannel() - 1, m.getControllerNumber(), m.getControllerValue(), now()); }
    }
    void sendToGrid (const std::vector<grid::Host::Bytes>& out)
    {
        const std::lock_guard<std::mutex> g (outLock);
        for (const auto& b : out)
        {
            if (b.size() > 6 && b[5] >= 64 && b[5] < 80) ++wentOut[b[5] - 64];
            bytesOut += (int) b.size();
            if (gridOut != nullptr) gridOut->sendMessageNow (juce::MidiMessage (b.data(), (int) b.size()));
            if (gridTap) gridTap (b);
        }
    }
    // What passed in the last while, as a line; and into the log when it is more than the Grid should be carrying,
    // when modules were coming and going, and once a minute anyway.
    void countTraffic (double t)
    {
        const double span = std::max (1.0, t - lastCount);
        lastCount = t;
        int o[16], i[8], oAll = 0, iAll = 0;
        for (int k = 0; k < 16; ++k) { o[k] = wentOut[k].exchange (0); oAll += o[k]; }
        for (int k = 0; k < 8; ++k) { i[k] = cameIn[k].exchange (0); iAll += i[k]; }
        const int bo = bytesOut.exchange (0), bi = bytesIn.exchange (0);
        if (oAll + iAll == 0) { trafficSaid.clear(); return; }       // (no Grid, or one on another page: nothing to say)
        auto per = [span] (int n) { return juce::String ((double) n / span, 1); };
        // out: 65 WELCOME 66 REJECT 67 lights 68 ACK 69 RESYNC 70 CLOCK 71 STEPS 72 GRID 73 LOOK; in: 1 HELLO 2 OBSERVE 3 READY 4 INPUT 5 BEAT, 0 plain controllers
        trafficSaid = "Grid, per second: out " + per (oAll) + " frames, " + per (bo) + " bytes (answers " + per (o[4]) + ", clock " + per (o[6]) + ", lights " + per (o[3]) + ", bars " + per (o[7] + o[8])
                    + ", welcomes " + per (o[1]) + ", come-agains " + per (o[5]) + ", refusals " + per (o[2]) + ")   in " + per (iAll) + ", " + per (bi) + " bytes (beats " + per (i[5]) + ", turns and presses " + per (i[4])
                    + ", tape faders " + per (i[0]) + ", hellos " + per (i[1]) + ")   modules in: " + juce::String (host.modulesIn()) + " of 6";
        // (and what the wire did to it: frames that would not decode, frames that came late or twice, frames of a session that is over)
        const auto w = host.wire();
        const long broken = w.broken - wireWas.broken, late = w.late - wireWas.late, over = w.otherSession - wireWas.otherSession;
        wireWas = w;
        if (broken + late + over > 0) trafficSaid += "   wire: " + juce::String (broken) + " broken, " + juce::String (late) + " late or twice, " + juce::String (over) + " of a session that is over";
        const bool restless = o[1] + o[2] + o[5] + i[1] > 0, heavy = (double) (oAll + iAll) / span > 120.0, rough = broken > 0 || late + over > 5;       // (a frame or two late in ten seconds is an ordinary wire)
        if (restless || heavy || rough || t - lastBase > 60.0)
        {
            lastBase = t;
            logged (trafficSaid + (heavy ? "   <- more than the Grid carries well" : "") + (restless ? "   <- modules coming or going" : "") + (rough ? "   <- the wire is losing or shuffling frames" : ""));
        }
    }
    void gridLoop()
    {
        std::vector<grid::Host::Bytes> out;
        Shown s;
        grid::Host::StepClock ck;
        while (! gridStop.load())
        {
            const bool have = feed.latest (s);
            out.clear();
            const double t = now();
            const bool timed = have && timeMap.ready();
            if (timed)
            {
                // when the sample this picture was true at is heard, on the clock the host keeps
                ck.run = s.started != 0 && s.follow != 2;
                ck.pos = s.pos16;
                ck.period = s.per16 / fs;
                ck.at = t + (timeMap.wallOf (s.at) + latency + lightOffsetMs.load() * 0.001 - steadyNow());
            }
            host.service (t, have ? &s : nullptr, out, timed ? &ck : nullptr);
            if (! out.empty()) sendToGrid (out);
            juce::Thread::sleep (5);
        }
    }

    // ---- what the engine has to say (the message thread)
    void timerCallback() override
    {
        // the session is written every twenty seconds, so a crash or a pulled plug costs little
        const double t = now();
        if (t - lastSnap > 20.0) { lastSnap = t; const std::lock_guard<std::mutex> g (ctlLock); engine.requestSnapshot(); }
        // a Grid plugged in, or pulled, while it runs: found, or let go, without a word of sound. (Opened again only
        // when the port it has is no longer there, or when it has none and one has appeared: never on a count.)
        if (t - lastPorts > 2.0)
        {
            lastPorts = t;
            bool mine = false, any = false;
            juce::String ports;
            for (const auto& d : juce::MidiInput::getAvailableDevices())
            {
                if (gridInId.isNotEmpty() && d.identifier == gridInId) mine = true;
                if (d.name.containsIgnoreCase ("grid") || d.name.containsIgnoreCase ("intech")) any = true;
                ports += d.identifier + "\n";
            }
            if (gridInId.isNotEmpty() && ! mine) { closeGrid(); portsTried.clear(); gridSaid = "the Grid has gone (unplugged?). EchoT8pe plays on"; said (gridSaid); }
            // (one that is there and would not open is tried again when the ports change, not every two seconds)
            else if (gridInId.isEmpty() && any && ports != portsTried) { openGrid(); said (gridSaid); }
        }
        if (t - lastCount >= 10.0) countTraffic (t);
        passOn();
    }

public:
    // What the Grid host and the engine have had to say since last asked: into the log. (The message thread: the
    // timer, twenty times a second; the checks, which have no timer, by hand.)
    void passOn()
    {
        // the host: to the foot of the window only if it is something to be done
        {
            std::vector<juce::String> lines;
            { const std::lock_guard<std::mutex> g (heardLock); lines.swap (heardFromHost); }
            for (const auto& l : lines)
            {
                // (the ones that say a profile is wrong, missing, doubled or on the wrong module: those need a hand)
                const bool toDo = l.containsIgnoreCase ("load the profiles") || l.containsIgnoreCase ("load grid/profiles") || l.contains ("same profile")
                               || l.contains ("wrong profile") || l.startsWith ("check:")
                               // (and the Grid gone to another page, or gone altogether: nothing on it answers until it is back)
                               || l.contains ("SF-000 page") || l.contains ("the Grid has gone quiet");
                if (toDo) said ("Grid: " + l.replace ("this Canyon", "this EchoT8pe")); else logged (l.startsWith ("hands:") || l.startsWith ("  ") ? l : "hands: " + l);
            }
        }
        // what the engine had to say: into the log (a take, a mute, a chord: none of it needs reading while playing)
        Note n;
        char text[200];
        while (engine.popNote (n))
        {
            if (n.kind == Note::Cycle) continue;
            if (n.kind == Note::SessionAsk) { toggleRecording (false); continue; }
            logged (juce::String (juce::CharPointer_UTF8 (noteText (n, text, sizeof text))));
        }
    }
    // For the checks: a message from the Grid, as its port would hand it over; every frame that goes to the Grid,
    // as it goes; and the count of what has passed, now.
    void fromGrid (const juce::MidiMessage& m) { handleIncomingMidiMessage (nullptr, m); }
    std::function<void (const grid::Host::Bytes&)> gridTap;
    juce::String countNow() { countTraffic (lastCount + 10.0); return trafficSaid; }

    std::atomic<double> lightOffsetMs { 0.0 };      // the Grid's lights against the sound (as --light-offset)

private:
    void said (const juce::String& line) { if (onLog) onLog (line); if (onLine) onLine (line); }
    void logged (const juce::String& line) { if (onLog) onLog (line); }

private:
    juce::File data;
    double fs = 0.0, rateNow = 0.0, latency = 0.012;
    long long samples = 0;
    TimeMap timeMap;
    Recorder recorder;
    std::array<std::atomic<double>, kNumParams> movedAt_ {};
    void moved (const ControlEvent& ev) { if (ev.type == ControlEvent::Abs || ev.type == ControlEvent::EncTicks) moved ((int) ev.id); }
    std::atomic<bool> started { false }, gridStop { false };
    std::thread gridThread;
    std::vector<std::unique_ptr<juce::MidiInput>> midiIns;
    std::unique_ptr<juce::MidiOutput> gridOut;
    std::mutex outLock, setLock, heardLock, ctlLock;
    std::vector<juce::String> heardFromHost;
    juce::String gridInId, trafficSaid;
    juce::String portsTried;                // the MIDI inputs there were when the Grid was last looked for
    std::atomic<int> wentOut[16] {}, cameIn[8] {}, bytesOut { 0 }, bytesIn { 0 };
    double lastCount = 0.0, lastBase = 0.0;
    grid::Host::Wire wireWas;
    std::atomic<int> busy { 0 };            // sets being laid on or written out, off the message thread
    juce::String deviceSaid, gridSaid, sessionSaid;
    double lastSnap = 0.0, lastPorts = 0.0;
};

} // namespace canyon
