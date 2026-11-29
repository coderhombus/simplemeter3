// Integration tests that run the real processor and editor (JUCE linked in).
// Build/run:  xmake build simplemeter3_HostTests && xmake run simplemeter3_HostTests
// Editor tests need a display (on a headless Linux box: Xvfb :99 & DISPLAY=:99 ...);
// they are skipped when none is available.

#include "../TestHarness.h"

#include <JuceHeader.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cstring>
#include <memory>
#include <thread>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
std::unique_ptr<Simplemeter3AudioProcessor> makeProcessor()
{
    return std::unique_ptr<Simplemeter3AudioProcessor> (static_cast<Simplemeter3AudioProcessor*> (createPluginFilter()));
}

juce::AudioProcessor::BusesLayout layout (const juce::AudioChannelSet& in, const juce::AudioChannelSet& out)
{
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (in);
    l.outputBuses.add (out);
    return l;
}

/** Runs fn on the JUCE message thread and waits for it. */
template <typename Fn>
void onMessageThread (Fn&& fn)
{
    juce::MessageManager::callSync (std::forward<Fn> (fn));
}

/** createEditorAndMakeActive() in JUCE 9, createEditorIfNeeded() before. */
juce::AudioProcessorEditor* openEditor (juce::AudioProcessor& p)
{
   #if JUCE_MAJOR_VERSION >= 9
    return p.createEditorAndMakeActive();
   #else
    return p.createEditorIfNeeded();
   #endif
}

/** Lets the message thread and the GL render thread run for a while. */
void pump (int ms) { juce::Thread::sleep (ms); }

bool hasDisplay()
{
   #if JUCE_LINUX
    // JUCE 8 can't open top-level windows on a bare Xvfb (no window manager): X BadAtom,
    // even for a plain juce::Component. JUCE 9 can, so Linux CI runs these with JUCE 9.
    if (JUCE_MAJOR_VERSION < 9)
        return false;
    return std::getenv ("DISPLAY") != nullptr;
   #else
    return true;
   #endif
}
} // namespace

TEST_CASE ("Host: supported bus layouts")
{
    auto p = makeProcessor();
    using CS = juce::AudioChannelSet;
    CHECK (p->checkBusesLayoutSupported (layout (CS::mono(), CS::mono())));
    CHECK (p->checkBusesLayoutSupported (layout (CS::stereo(), CS::stereo())));
    CHECK (! p->checkBusesLayoutSupported (layout (CS::mono(), CS::stereo())));
    CHECK (! p->checkBusesLayoutSupported (layout (CS::disabled(), CS::disabled())));
    CHECK (p->checkBusesLayoutSupported (layout (CS::create5point1(), CS::create5point1())) == (sm3::config::kMaxChannels >= 6));
    CHECK (p->checkBusesLayoutSupported (layout (CS::discreteChannels (16), CS::discreteChannels (16))) == (sm3::config::kMaxChannels >= 16));
}

TEST_CASE ("Host: processBlock meters input and output")
{
    auto p = makeProcessor();
    p->setPlayConfigDetails (2, 2, 48000.0, 256);
    p->prepareToPlay (48000.0, 256);

    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    for (int block = 0; block < 200; ++block)
    {
        for (int i = 0; i < 256; ++i)
        {
            const float s = std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f * float (block * 256 + i) / 48000.0f);
            buffer.setSample (0, i, s);
            buffer.setSample (1, i, 0.5f * s);
        }
        p->processBlock (buffer, midi);
    }

    for (int m = 0; m < Simplemeter3AudioProcessor::numMeters; ++m)
    {
        auto& meter = p->getMeter (m);
        CHECK (meter.getNumChannels() == 2);
        CHECK_NEAR (juce::Decibels::gainToDecibels (meter.getRms (0)), -3.0103, 0.01);
        CHECK_NEAR (juce::Decibels::gainToDecibels (meter.getRms (1)), -9.0309, 0.01);
        CHECK_NEAR (meter.takePeak (0), 1.0, 1.0e-3);
    }

    // Host changes the channel count (e.g. REAPER pins): prepare again with mono.
    REQUIRE (p->setBusesLayout (layout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono())));
    p->prepareToPlay (44100.0, 32);
    CHECK (p->getMeter (0).getNumChannels() == 1);
    juce::AudioBuffer<float> mono (1, 32);
    mono.clear();
    p->processBlock (mono, midi);
}

TEST_CASE ("Host: state round trip")
{
    auto a = makeProcessor();
    auto s = a->getSettings();
    s.rmsWindowMs = 1000.0f;
    s.rmsMode = sm3::dsp::RmsMode::Exponential;
    s.range = { -60.0f, 12.0f, 2.0f };
    s.tickStepDb = 3.0f;
    s.showTickLabels = false;
    s.editorWidth = 900;
    s.editorHeight = 600;
    a->setSettings (s);
    a->setGuiLayout (juce::String::fromUTF8 ("[Window][Default \xc2\xb7 Main]\nPos=0,0\n"));

    juce::MemoryBlock state;
    a->getStateInformation (state);

    auto b = makeProcessor();
    b->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (b->getSettings() == s);
    CHECK (b->getGuiLayout() == a->getGuiLayout());
    CHECK (b->getMeter (0).getWindowMs() == 1000.0f);
    CHECK (b->getMeter (1).getMode() == sm3::dsp::RmsMode::Exponential);
}

TEST_CASE ("Host: invalid and legacy state")
{
    auto p = makeProcessor();
    auto custom = p->getSettings();
    custom.rmsWindowMs = 42.0f;
    p->setSettings (custom);

    // Garbage, empty and truncated data are ignored.
    const char garbage[] = "definitely not a plugin state";
    p->setStateInformation (garbage, sizeof (garbage));
    p->setStateInformation (nullptr, 0);
    juce::MemoryBlock state;
    p->getStateInformation (state);
    p->setStateInformation (state.getData(), static_cast<int> (state.getSize() / 2));
    CHECK (p->getSettings().rmsWindowMs == 42.0f);

    // State written by the pre-refactor version: layout kept, settings default.
    juce::XmlElement legacy ("State");
    legacy.createNewChildElement ("simplemeter3")->setAttribute ("meterRMS", 300.0);
    legacy.createNewChildElement ("ImGui")->setAttribute ("layout", "legacy-layout");
    juce::MemoryBlock legacyData;
    juce::AudioProcessor::copyXmlToBinary (legacy, legacyData);
    p->setStateInformation (legacyData.getData(), static_cast<int> (legacyData.getSize()));
    CHECK (p->getGuiLayout() == "legacy-layout");
    CHECK (p->getSettings() == sm3::state::MeterSettings {});

    // Out-of-range values are clamped on load.
    juce::XmlElement bad ("SimpleMeter3State");
    auto* ms = bad.createNewChildElement ("MeterSettings");
    ms->setAttribute ("meterMinDb", 20.0);
    ms->setAttribute ("meterMaxDb", 20.0);
    ms->setAttribute ("rmsWindowMs", -5.0);
    juce::MemoryBlock badData;
    juce::AudioProcessor::copyXmlToBinary (bad, badData);
    p->setStateInformation (badData.getData(), static_cast<int> (badData.getSize()));
    const auto loaded = p->getSettings();
    CHECK (loaded.range.minDb < loaded.range.maxDb);
    CHECK (loaded.rmsWindowMs == sm3::dsp::LevelMeter::kMinWindowMs);
}

TEST_CASE ("Host: editor open/close cycles, before and after prepareToPlay")
{
    if (! hasDisplay())
    {
        std::printf ("    (skipped: no display, or JUCE < 9 on Linux)\n");
        return;
    }

    auto a = makeProcessor();
    auto b = makeProcessor();

    for (int cycle = 0; cycle < 12; ++cycle)
    {
        if (cycle == 4)
        {
            a->prepareToPlay (48000.0, 64);
            b->prepareToPlay (48000.0, 64);
        }

        // Two instances open at once (shared GL render thread); close one, keep the other running.
        std::unique_ptr<juce::AudioProcessorEditor> ea, eb;
        onMessageThread ([&] {
            ea.reset (openEditor (*a));
            eb.reset (openEditor (*b));
            for (auto* e : { ea.get(), eb.get() })
            {
                e->addToDesktop (juce::ComponentPeer::windowHasTitleBar | juce::ComponentPeer::windowAppearsOnTaskbar);
                e->setVisible (true);
            }
        });
        pump (cycle % 3 == 0 ? 5 : 250); // includes closing immediately after opening

        onMessageThread ([&] { ea->setSize (ea->getWidth() + 40, ea->getHeight() + 30); }); // resize while rendering
        if (cycle % 2 == 0)
        {
            onMessageThread ([&] { ea->setVisible (false); }); // GL context closes; ImGui state survives
            pump (50);
            onMessageThread ([&] { ea->setVisible (true); });
        }
        pump (100);

        onMessageThread ([&] { a->editorBeingDeleted (ea.get()); ea.reset(); });
        pump (100);
        onMessageThread ([&] { b->editorBeingDeleted (eb.get()); eb.reset(); });
    }

    // The editor stored its size and (from the GL thread, so it really rendered) its ImGui layout.
    CHECK (a->getSettings().editorWidth > sm3::state::MeterSettings {}.editorWidth);
    CHECK (a->getGuiLayout().contains ("Default"));
    CHECK (b->getGuiLayout().contains ("Default"));
}

TEST_CASE ("Host: visual check (SM3_VISUAL=1 only)")
{
    // Opens one editor and feeds a 1 kHz sine at -6 dBFS (L) and -20 dBFS (R) for
    // (with SM3_VISUAL_BURST, 0 dBFS for the first second)
    // SM3_VISUAL_SECONDS (default 6) so a screenshot can be compared with the expected levels:
    // L peak -6.0 / RMS -9.0 dBFS, R peak -20.0 / RMS -23.0 dBFS.
    if (std::getenv ("SM3_VISUAL") == nullptr || ! hasDisplay())
        return;

    auto p = makeProcessor();
    p->setPlayConfigDetails (2, 2, 48000.0, 128);
    p->prepareToPlay (48000.0, 128);

    std::unique_ptr<juce::AudioProcessorEditor> editor;
    onMessageThread ([&] {
        editor.reset (openEditor (*p));
        editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar | juce::ComponentPeer::windowAppearsOnTaskbar);
        editor->setTopLeftPosition (100, 100);
        editor->setVisible (true);
    });

    // SM3_RESIZE_STORM: 60 programmatic resizes (10 ms apart) after one second.
    if (std::getenv ("SM3_RESIZE_STORM") != nullptr)
    {
        juce::Thread::sleep (1000);
        for (int i = 0; i < 60; ++i)
        {
            onMessageThread ([&] { editor->setSize (600 + (i % 20) * 15, 400 + (i % 20) * 12); });
            juce::Thread::sleep (10);
        }
    }
    const char* secondsEnv = std::getenv ("SM3_VISUAL_SECONDS");
    const int seconds = secondsEnv != nullptr ? std::atoi (secondsEnv) : 6;
    juce::AudioBuffer<float> buffer (2, 128);
    juce::MidiBuffer midi;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    long n = 0;
    while (juce::Time::getMillisecondCounterHiRes() - start < seconds * 1000.0)
    {
        // SM3_VISUAL_BURST: the first second is at 0 dBFS, so the max holds read 0.00 until reset.
        const bool burst = std::getenv ("SM3_VISUAL_BURST") != nullptr && n < 48000;
        for (int i = 0; i < 128; ++i, ++n)
        {
            const float s = std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f * float (n % 48000) / 48000.0f);
            buffer.setSample (0, i, (burst ? 1.0f : 0.5011872f) * s);  // -6 dBFS
            buffer.setSample (1, i, (burst ? 1.0f : 0.1f) * s);        // -20 dBFS
        }
        p->processBlock (buffer, midi);
        juce::Thread::sleep (2); // ~ real time at 128 samples / 48 kHz
    }

    onMessageThread ([&] { p->editorBeingDeleted (editor.get()); editor.reset(); });
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::MessageManager::getInstance()->setCurrentThreadAsMessageThread();

    const char* filter = argc > 1 ? argv[1] : nullptr;
    int failed = 0, run = 0;

    // Tests run on this worker; the main thread runs the JUCE message loop.
    std::thread runner ([&] {
        for (const auto& test : sm3test::registry())
        {
            if (filter != nullptr && std::strstr (test.name, filter) == nullptr)
                continue;
            ++run;
            sm3test::currentFailures() = 0;
            try { test.fn(); }
            catch (const sm3test::RequireFailed&) {}
            const bool ok = sm3test::currentFailures() == 0;
            std::printf ("[%s] %s\n", ok ? " OK " : "FAIL", test.name);
            std::fflush (stdout);
            failed += ok ? 0 : 1;
        }
        juce::MessageManager::callAsync ([] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
    });

    juce::MessageManager::getInstance()->runDispatchLoop();
    runner.join();

    std::printf ("\n%d test case(s), %d failed\n", run, failed);
    return failed;
}
