#pragma once
// CANYON, the app - the player: the engine with a sound card, the Grid and a clock on it. It is the command-line
// Canyon's own engine, Grid host, feed, recorder and time map (../engine, ../app), driven through JUCE's audio and
// MIDI instead of miniaudio's and RtMidi's, so that it lives in an app with a window.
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

    // A line worth a human's eye (what the terminal Canyon prints). Called on the message thread.
    std::function<void (const juce::String&)> onLine;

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
    static juce::File setsDir()      { return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Canyon/Sets"); }
    static juce::File sessionsDir()  { return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Canyon/Sessions"); }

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
        host.control = [this] (const ControlEvent& ev) { engine.control (ev); };
        host.say = [this] (const std::string& s) { said ("hands: " + juce::String (s)); };
        started = true;
        if (withSound)
        {
            devices.addAudioCallback (this);
            lastSnap = lastPorts = now();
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
        if (recorder.recording()) { recorder.stop(); engine.sessionRecording (false); }
        if (gridThread.joinable())
        {
            host.end();
            gridStop = true;
            gridThread.join();
            std::vector<grid::Host::Bytes> out;
            host.service (now(), nullptr, out);
            sendToGrid (out);
        }
        for (auto& in : midiIns) in->stop();
        midiIns.clear();
        gridOut.reset();
        devices.removeAudioCallback (this);
        devices.closeAudioDevice();
        feed.stop();
        engine.saveSession();                       // (the sound has stopped: where it stopped is written, tapes and knobs)
    }

    // ---- the hand on the screen: the same events a module would send
    void turn (int paramId, float detents)
    {
        if (Engine::paramIsStepped (paramId)) { const int n = (int) std::lround (std::abs (detents)); for (int i = 0; i < n; ++i) engine.encoderTicks (paramId, detents > 0 ? 1.0f : -1.0f, now()); }
        else engine.encoderTicks (paramId, detents * 127.0f / 80.0f, now());
    }
    void push (int paramId, bool down)   { engine.encoderPush (paramId, down, now()); }
    void move (int paramId, float v01)   { engine.setAbs (paramId, juce::jlimit (0.0f, 1.0f, v01), now()); }
    void press (int button, bool down)   { engine.button (button, down, now()); }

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
                const int n = loadSet (engine, path, fs, lines, true);
                juce::String all = n > 0 ? "set \"" + name + "\": " + juce::String (n) + (n == 1 ? " strip" : " strips") + " laid on" : "set \"" + name + "\": no sound files found in it";
                for (const auto& l : lines) juce::Logger::writeToLog (juce::String (l));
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
    void toggleRecording()
    {
        if (recorder.recording())
        {
            const double secs = recorder.stop();
            engine.sessionRecording (false);
            said ("recording stopped: " + juce::String (secs, 1) + " s in " + sessionsDir().getFullPathName());
        }
        else
        {
            sessionsDir().createDirectory();
            std::string why;
            if (recorder.start (sessionsDir().getFullPathName().toStdString(), "canyon " + Recorder::stamp(), (int) std::lround (fs), &why))
            { engine.sessionRecording (true); said ("recording the session to " + sessionsDir().getFullPathName()); }
            else said ("cannot record: " + juce::String (why));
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
            if (samples % 256 < 64) { feed.pump(); std::vector<grid::Host::Bytes> out; Shown s; const bool have = feed.latest (s); host.service (now(), have ? &s : nullptr, out); }
        }
        feed.pump();
    }

    double now() const { return juce::Time::getMillisecondCounterHiRes() * 0.001; }
    juce::String sessionLine() const { return sessionSaid; }
    // Open (again) whatever looks like the Grid. Called at the start and from SETUP.
    void openGrid()
    {
        for (auto& in : midiIns) in->stop();
        midiIns.clear();
        { const std::lock_guard<std::mutex> g (outLock); gridOut.reset(); }
        juce::StringArray found;
        auto like = [] (const juce::String& n) { return n.containsIgnoreCase ("grid") || n.containsIgnoreCase ("intech"); };
        for (const auto& d : juce::MidiInput::getAvailableDevices())
            if (like (d.name))
                if (auto in = juce::MidiInput::openDevice (d.identifier, this)) { in->start(); midiIns.push_back (std::move (in)); found.addIfNotAlreadyThere (d.name); }
        for (const auto& d : juce::MidiOutput::getAvailableDevices())
            if (like (d.name))
            {
                const std::lock_guard<std::mutex> g (outLock);
                if (gridOut == nullptr) gridOut = juce::MidiOutput::openDevice (d.identifier);
            }
        gridsSeen = found.size();
        gridSaid = found.isEmpty() ? "no Grid found (plug it in; or Setup > Find the Grid)"
                                   : "Grid: " + found.joinIntoString (", ") + (gridOut != nullptr ? "" : " (no way to answer it: no MIDI output of that name)");
        if (started.load()) host.begin (now());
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
                deviceSaid += ". Canyon was started at " + juce::String (fs / 1000.0, 1) + " kHz: quit and open it again to play at the card's new rate";
        }
        else deviceSaid = "no sound card";
    }

    // ---- the Grid
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (m.isSysEx()) host.receive (m.getRawData(), (size_t) m.getRawDataSize(), now());
        else if (m.isController()) host.plain (m.getChannel() - 1, m.getControllerNumber(), m.getControllerValue(), now());
    }
    void sendToGrid (const std::vector<grid::Host::Bytes>& out)
    {
        const std::lock_guard<std::mutex> g (outLock);
        if (gridOut == nullptr) return;
        for (const auto& b : out) gridOut->sendMessageNow (juce::MidiMessage (b.data(), (int) b.size()));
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
        if (t - lastSnap > 20.0) { lastSnap = t; engine.requestSnapshot(); }
        // a Grid plugged in, or pulled, while Canyon runs: found, or let go, without a word of sound
        if (t - lastPorts > 2.0)
        {
            lastPorts = t;
            int there = 0;
            for (const auto& d : juce::MidiInput::getAvailableDevices()) if (d.name.containsIgnoreCase ("grid") || d.name.containsIgnoreCase ("intech")) ++there;
            if (there != gridsSeen) { gridsSeen = there; openGrid(); said (gridSaid); }
        }
        Note n;
        char text[200];
        while (engine.popNote (n))
        {
            if (n.kind == Note::Cycle) continue;
            if (n.kind == Note::SessionAsk) { toggleRecording(); continue; }
            said (noteText (n, text, sizeof text));
        }
    }
    void said (const juce::String& line) { if (onLine) onLine (line); }

public:
    std::atomic<double> lightOffsetMs { 0.0 };      // the Grid's lights against the sound (as --light-offset)

private:
    juce::File data;
    double fs = 0.0, rateNow = 0.0, latency = 0.012;
    long long samples = 0;
    TimeMap timeMap;
    Recorder recorder;
    std::atomic<bool> started { false }, gridStop { false };
    std::thread gridThread;
    std::vector<std::unique_ptr<juce::MidiInput>> midiIns;
    std::unique_ptr<juce::MidiOutput> gridOut;
    std::mutex outLock, setLock;
    std::atomic<int> busy { 0 };            // sets being laid on or written out, off the message thread
    juce::String deviceSaid, gridSaid, sessionSaid;
    double lastSnap = 0.0, lastPorts = 0.0;
    int gridsSeen = 0;
};

} // namespace canyon
