// Integration tests that run the real processor and editor (JUCE linked in).
// Build/run:  xmake build simplemeter3_HostTests && xmake run simplemeter3_HostTests
// Editor tests need a display (on a headless Linux box: Xvfb :99 & DISPLAY=:99 ...);
// they are skipped when none is available.

#include "framework/TestHarness.h"

#include <JuceHeader.h>

#include "app/PluginEditor.h"
#include "app/PluginIdentity.h"
#include "app/PluginProcessor.h"
#include "framework/AllocationCounter.h"

#include <atomic>
#include <map>
#include <cstdlib>
#include <cstring>
#include <new>
#include <memory>
#include <thread>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

//==============================================================================
// Allocation counter: counts operator new on threads that opted in (see AllocationCounter.h).
namespace asx::test
{
thread_local bool countAllocations = false;
std::atomic<long> allocationCount { 0 };
} // namespace asx::test

namespace
{
using asx::app::PluginProcessor;

/** <PREFIX>_<suffix> from the environment (PluginIdentity.h), or nullptr when unset. */
const char* testEnv (const char* suffix)
{
    static std::map<std::string, std::string> cache; // keeps the returned strings alive (test thread only)
    const auto value = asx::app::identity::environmentVariable (suffix);
    if (value.isEmpty())
        return nullptr;
    return (cache[suffix] = value.toStdString()).c_str();
}
using asx::test::countAllocations;
using asx::test::allocationCount;

void* countedAlloc (std::size_t size)
{
    if (countAllocations)
        allocationCount.fetch_add (1, std::memory_order_relaxed);
    if (void* p = std::malloc (size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}

void* countedAlignedAlloc (std::size_t size, std::align_val_t align)
{
    if (countAllocations)
        allocationCount.fetch_add (1, std::memory_order_relaxed);
    const auto a = static_cast<std::size_t> (align);
    const std::size_t rounded = ((size == 0 ? 1 : size) + a - 1) / a * a;
    if (void* p = std::aligned_alloc (a, rounded))
        return p;
    throw std::bad_alloc();
}
} // namespace

void* operator new (std::size_t size) { return countedAlloc (size); }
void* operator new[] (std::size_t size) { return countedAlloc (size); }
void* operator new (std::size_t size, const std::nothrow_t&) noexcept { try { return countedAlloc (size); } catch (...) { return nullptr; } }
void* operator new[] (std::size_t size, const std::nothrow_t&) noexcept { try { return countedAlloc (size); } catch (...) { return nullptr; } }
void* operator new (std::size_t size, std::align_val_t a) { return countedAlignedAlloc (size, a); }
void* operator new[] (std::size_t size, std::align_val_t a) { return countedAlignedAlloc (size, a); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
void operator delete (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete[] (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::align_val_t) noexcept { std::free (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { std::free (p); }

namespace
{
std::unique_ptr<PluginProcessor> makeProcessor()
{
    return std::unique_ptr<PluginProcessor> (static_cast<PluginProcessor*> (createPluginFilter()));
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
    CHECK (p->checkBusesLayoutSupported (layout (CS::create5point1(), CS::create5point1())) == (asx::meter::kMaxChannels >= 6));
    CHECK (p->checkBusesLayoutSupported (layout (CS::discreteChannels (16), CS::discreteChannels (16))) == (asx::meter::kMaxChannels >= 16));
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

    for (int m = 0; m < asx::meter::MeterSection::count; ++m)
    {
        auto& engine = p->getMeters().getEngine (m);
        auto& meter = engine.getLevel();
        CHECK (engine.getNumChannels() == 2);
        CHECK_NEAR (juce::Decibels::gainToDecibels (meter.getRms (0)), -3.0103, 0.01);
        CHECK_NEAR (juce::Decibels::gainToDecibels (meter.getRms (1)), -9.0309, 0.01);
        CHECK_NEAR (meter.takePeak (0), 1.0, 1.0e-3);
    }

    // Host changes the channel count (e.g. REAPER pins): prepare again with mono.
    REQUIRE (p->setBusesLayout (layout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono())));
    p->prepareToPlay (44100.0, 32);
    CHECK (p->getMeters().getEngine (0).getNumChannels() == 1);
    juce::AudioBuffer<float> mono (1, 32);
    mono.clear();
    p->processBlock (mono, midi);
}

TEST_CASE ("Host: state round trip (parameters, meter settings, editor state)")
{
    auto a = makeProcessor();
    auto s = a->meterSettings().get();
    s.rmsWindowMs = 1000.0f;
    s.rmsMode = asx::meter::dsp::RmsMode::Exponential;
    s.range = { -60.0f, 12.0f, 2.0f };
    s.tickStepDb = 3.0f;
    s.showTickLabels = false;
    a->meterSettings().set (s);
    a->editorState().update ([] (asx::fw::state::EditorState& e) {
        e.width = 900;
        e.height = 600;
        e.showTabBar = false;
        e.allowKeyboardInput = false;
        e.layout = "[Window][###main]\nPos=0,0\n\xc2\xb7 unicode survives\n";
        e.bottomTab = "channelStrip";
    });

    juce::MemoryBlock state;
    a->getStateInformation (state);

    auto b = makeProcessor();
    b->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (b->meterSettings().get() == s);
    CHECK (b->editorState().get() == a->editorState().get());
    CHECK (b->getMeters().getEngine (0).getLevel().getWindowMs() == 1000.0f); // pushed to the meters
    CHECK (b->getMeters().getEngine (1).getLevel().getMode() == asx::meter::dsp::RmsMode::Exponential);

    // The saved format: root named after the plugin, a version, one child per section.
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    CHECK (xml->getTagName() == "SimpleMeter3State");
    CHECK (xml->getIntAttribute ("stateVersion") == 1);
    CHECK (xml->getChildByName ("Parameters") != nullptr);
    CHECK (xml->getChildByName ("MeterSettings") != nullptr);
    CHECK (xml->getChildByName ("Editor") != nullptr);
    CHECK (xml->getChildByName ("MeterSettings")->getDoubleAttribute ("rmsWindowMs") == 1000.0);
    CHECK (xml->getChildByName ("Editor")->getIntAttribute ("width") == 900);
}

TEST_CASE ("Host: invalid, foreign and partial state")
{
    auto p = makeProcessor();
    auto custom = p->meterSettings().get();
    custom.rmsWindowMs = 42.0f;
    p->meterSettings().set (custom);

    // Garbage, empty, truncated and foreign data are ignored (nothing changes).
    const char garbage[] = "definitely not a plugin state";
    p->setStateInformation (garbage, sizeof (garbage));
    p->setStateInformation (nullptr, 0);
    juce::MemoryBlock state;
    p->getStateInformation (state);
    p->setStateInformation (state.getData(), static_cast<int> (state.getSize() / 2));
    juce::XmlElement foreign ("SomeOtherPluginState");
    foreign.createNewChildElement ("MeterSettings")->setAttribute ("rmsWindowMs", 5.0);
    juce::MemoryBlock foreignData;
    juce::AudioProcessor::copyXmlToBinary (foreign, foreignData);
    p->setStateInformation (foreignData.getData(), static_cast<int> (foreignData.getSize()));
    CHECK (p->meterSettings().get().rmsWindowMs == 42.0f);

    // Missing sections and keys load as defaults; out-of-range values are clamped.
    juce::XmlElement partial ("SimpleMeter3State");
    auto* ms = partial.createNewChildElement ("MeterSettings");
    ms->setAttribute ("meterMinDb", 20.0);
    ms->setAttribute ("meterMaxDb", 20.0);
    ms->setAttribute ("rmsWindowMs", -5.0);
    juce::MemoryBlock partialData;
    juce::AudioProcessor::copyXmlToBinary (partial, partialData);
    p->setStateInformation (partialData.getData(), static_cast<int> (partialData.getSize()));
    const auto loaded = p->meterSettings().get();
    CHECK (loaded.range.minDb < loaded.range.maxDb);
    CHECK (loaded.rmsWindowMs == asx::meter::dsp::LevelMeter::kMinWindowMs);
    CHECK (loaded.showPeakReadout == asx::meter::MeterSettings {}.showPeakReadout);
    CHECK (p->editorState().get() == asx::fw::state::EditorState {}); // no Editor section: defaults

    // A newer version's state: what this version understands still loads.
    juce::XmlElement newer ("SimpleMeter3State");
    newer.setAttribute ("stateVersion", 99);
    newer.createNewChildElement ("MeterSettings")->setAttribute ("rmsWindowMs", 500.0);
    juce::MemoryBlock newerData;
    juce::AudioProcessor::copyXmlToBinary (newer, newerData);
    p->setStateInformation (newerData.getData(), static_cast<int> (newerData.getSize()));
    CHECK (p->meterSettings().get().rmsWindowMs == 500.0f);
}

namespace
{
/** Play head whose transport state the test controls. */
struct FakePlayHead final : juce::AudioPlayHead
{
    bool playing = false;
    bool hasInfo = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        if (! hasInfo)
            return {};
        PositionInfo info;
        info.setIsPlaying (playing);
        return info;
    }
};

void fill (juce::AudioBuffer<float>& b, float gain, long& n, double fs)
{
    for (int i = 0; i < b.getNumSamples(); ++i, ++n)
    {
        const float s = gain * static_cast<float> (std::sin (2.0 * juce::MathConstants<double>::pi * 997.0 * static_cast<double> (n) / fs));
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            b.setSample (ch, i, s);
    }
}

/** Runs the processor for `seconds` of a sine at `gain`. */
void run (PluginProcessor& p, juce::AudioBuffer<float>& b, float gain, double seconds, long& n, double fs = 48000.0)
{
    juce::MidiBuffer midi;
    const long blocks = static_cast<long> (seconds * fs / b.getNumSamples());
    for (long i = 0; i < blocks; ++i)
    {
        fill (b, gain, n, fs);
        p.processBlock (b, midi);
    }
}
} // namespace

TEST_CASE ("Host: surround and large channel layouts")
{
    using CS = juce::AudioChannelSet;
    auto p = makeProcessor();
    CHECK (asx::meter::kMaxChannels == 64);
    CHECK (p->checkBusesLayoutSupported (layout (CS::create7point1point4(), CS::create7point1point4())));
    CHECK (p->checkBusesLayoutSupported (layout (CS::discreteChannels (64), CS::discreteChannels (64))));
    CHECK (! p->checkBusesLayoutSupported (layout (CS::discreteChannels (65), CS::discreteChannels (65))));
    CHECK (p->checkBusesLayoutSupported (layout (CS::ambisonic (3), CS::ambisonic (3))));

    // 5.1: L R C Lfe Ls Rs -> weights 1 1 1 0 1.41 1.41
    REQUIRE (p->setBusesLayout (layout (CS::create5point1(), CS::create5point1())));
    p->prepareToPlay (48000.0, 256);
    {
        const auto info = p->getMeters().getLayoutInfo();
        CHECK (info.numChannels == 6);
        const auto set = CS::create5point1();
        for (int ch = 0; ch < 6; ++ch)
        {
            const auto type = set.getTypeOfChannel (ch);
            const float expected = type == CS::LFE ? 0.0f
                                 : (type == CS::leftSurround || type == CS::rightSurround) ? 1.41f : 1.0f;
            CHECK_NEAR (info.loudnessWeights[static_cast<size_t> (ch)], expected, 1.0e-6);
            CHECK (std::strlen (info.names[static_cast<size_t> (ch)].data()) > 0);
        }
        CHECK (p->getMeters().getEngine (1).getNumChannels() == 6);
    }

    // A sine on every channel of 5.1: LFE ignored, surrounds +1.5 dB (10 log10 1.41).
    {
        juce::AudioBuffer<float> b (6, 480);
        long n = 0;
        run (*p, b, 0.1f, 4.0, n);
        const float m = p->getMeters().getEngine (1).getLoudness().momentary;
        // Compared with the same sine on one (mono) channel: L R C at weight 1, Ls Rs at 1.41,
        // Lfe at 0 -> 3 + 2 * 1.41 = 5.82 times the power, +7.65 dB.
        juce::AudioBuffer<float> one (1, 480);
        auto mono = makeProcessor();
        REQUIRE (mono->setBusesLayout (layout (CS::mono(), CS::mono())));
        mono->prepareToPlay (48000.0, 480);
        long n1 = 0;
        run (*mono, one, 0.1f, 4.0, n1);
        const float m1 = mono->getMeters().getEngine (1).getLoudness().momentary;
        CHECK_NEAR (m - m1, 10.0 * std::log10 (5.82), 0.05);
    }

    // 7.1.4 and 64 discrete: everything prepared and named; discrete channels are numbered.
    REQUIRE (p->setBusesLayout (layout (CS::create7point1point4(), CS::create7point1point4())));
    p->prepareToPlay (48000.0, 256);
    CHECK (p->getMeters().getLayoutInfo().numChannels == 12);
    const auto gen = p->getMeters().getLayoutGeneration();
    REQUIRE (p->setBusesLayout (layout (CS::discreteChannels (64), CS::discreteChannels (64))));
    p->prepareToPlay (192000.0, 256);
    CHECK (p->getMeters().getLayoutGeneration() != gen);
    const auto info64 = p->getMeters().getLayoutInfo();
    CHECK (info64.numChannels == 64);
    CHECK (std::strcmp (info64.names[0].data(), "1") == 0);
    CHECK (std::strcmp (info64.names[63].data(), "64") == 0);
    CHECK (p->getMeters().getEngine (0).getNumChannels() == 64);
    {
        juce::AudioBuffer<float> b (64, 512);
        long n = 0;
        run (*p, b, 0.5f, 0.5, n, 192000.0);
        CHECK_NEAR (juce::Decibels::gainToDecibels (p->getMeters().getEngine (0).getLevel().getRms (63)), -9.03, 0.05);
    }
}

TEST_CASE ("Host: parameters (IDs are permanent) and the processing chain")
{
    auto p = makeProcessor();

    // The released IDs, in order. Never change this list: add to the end, don't rename.
    juce::StringArray ids;
    for (auto* param : p->getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (param))
            ids.add (withId->paramID);
    CHECK (ids == juce::StringArray ({ "inputGain", "outputGain", "pluginBypass" }));
    // The VST3 bypass is the plugin's own hidden "Host Bypass" (so JUCE adds no anonymous
    // "Bypass"): not in the parameter list, not automatable, separate from Plugin Bypass.
    auto* hostBypass = p->getBypassParameter();
    REQUIRE (hostBypass != nullptr);
    CHECK (hostBypass->getName (32) == "Host Bypass");
    CHECK (! hostBypass->isAutomatable());
    CHECK (! p->getParameters().contains (hostBypass));

    // +6 dB input gain: the output meter reads 6 dB above the input meter. Plugin bypass:
    // the output is the input again.
    p->setPlayConfigDetails (2, 2, 48000.0, 480);
    p->prepareToPlay (48000.0, 480);
    CHECK (p->getLatencySamples() == 0);
    auto* gain = p->params.getParameter ("inputGain");
    gain->setValueNotifyingHost (gain->convertTo0to1 (6.0f));

    juce::AudioBuffer<float> b (2, 480);
    juce::MidiBuffer midi;
    long n = 0;
    for (int i = 0; i < 50; ++i)
    {
        fill (b, 0.25f, n, 48000.0);
        p->processBlock (b, midi);
    }
    auto& meters = p->getMeters();
    const float inRms = meters.getEngine (0).getLevel().getRms (0), outRms = meters.getEngine (1).getLevel().getRms (0);
    CHECK_NEAR (juce::Decibels::gainToDecibels (outRms) - juce::Decibels::gainToDecibels (inRms), 6.0, 0.01);

    auto* bypass = p->params.getParameter ("pluginBypass");
    bypass->setValueNotifyingHost (1.0f);
    for (int i = 0; i < 50; ++i)
    {
        fill (b, 0.25f, n, 48000.0);
        p->processBlock (b, midi);
    }
    CHECK_NEAR (meters.getEngine (1).getLevel().getRms (0), meters.getEngine (0).getLevel().getRms (0), 1.0e-6);

    // Host Bypass: the plugin is off, the audio passes through bit for bit (gain still at +6 dB).
    bypass->setValueNotifyingHost (0.0f);
    hostBypass->setValueNotifyingHost (1.0f);
    fill (b, 0.25f, n, 48000.0);
    juce::AudioBuffer<float> input (b);
    p->processBlock (b, midi);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (b.getSample (ch, i) != input.getSample (ch, i))
            {
                CHECK (b.getSample (ch, i) == input.getSample (ch, i));
                return;
            }
    hostBypass->setValueNotifyingHost (0.0f);
}

TEST_CASE ("Host: reset on playback start")
{
    auto p = makeProcessor();
    p->setPlayConfigDetails (2, 2, 48000.0, 480);
    p->prepareToPlay (48000.0, 480);
    FakePlayHead head;
    p->setPlayHead (&head);
    auto s = p->meterSettings().get();
    s.resetHoldsOnPlayback = true;
    s.resetLoudnessOnPlayback = true;
    p->meterSettings().set (s);

    juce::AudioBuffer<float> b (2, 480);
    long n = 0;
    auto& out = p->getMeters().getEngine (1);

    // Loud while stopped, then quiet from playback start: integrated must only see the quiet part.
    run (*p, b, 1.0f, 3.0, n);
    const auto genBefore = out.getHoldResetGeneration();
    head.playing = true;
    run (*p, b, 0.1f, 5.0, n);
    CHECK (out.getHoldResetGeneration() == genBefore + 1); // exactly one reset per start
    // Two channels of a -20 dBFS (peak) 997 Hz sine: -23.0 LUFS each, -20.0 LUFS together.
    CHECK_NEAR (out.getLoudness().integrated, -20.0, 0.6);

    // Still playing (loop wraps, seeks): no further resets. Stop and start again: one more.
    run (*p, b, 0.1f, 1.0, n);
    CHECK (out.getHoldResetGeneration() == genBefore + 1);
    head.playing = false;
    run (*p, b, 0.1f, 0.5, n);
    head.playing = true;
    run (*p, b, 0.1f, 0.5, n);
    CHECK (out.getHoldResetGeneration() == genBefore + 2);

    // Default: loudness is NOT reset on playback (integrated keeps accumulating).
    s.resetLoudnessOnPlayback = false;
    p->meterSettings().set (s);
    head.playing = false;
    run (*p, b, 1.0f, 3.0, n); // loud, while stopped
    const float integratedBefore = out.getLoudness().integrated;
    head.playing = true;
    run (*p, b, 0.1f, 0.5, n);
    CHECK (out.getLoudness().integrated > integratedBefore - 1.0f); // loud part still counted
    CHECK (asx::meter::MeterSettings {}.resetLoudnessOnPlayback == false);
    CHECK (asx::meter::MeterSettings {}.resetHoldsOnPlayback == false);

    // No transport information: never resets. Offline renders report playing and reset once.
    head.hasInfo = false;
    const auto genNoInfo = out.getHoldResetGeneration();
    run (*p, b, 0.1f, 1.0, n);
    CHECK (out.getHoldResetGeneration() == genNoInfo);
    p->setPlayHead (nullptr);
    run (*p, b, 0.1f, 1.0, n);
    CHECK (out.getHoldResetGeneration() == genNoInfo);

    p->setNonRealtime (true);
    head.hasInfo = true;
    head.playing = false;
    p->setPlayHead (&head);
    p->prepareToPlay (48000.0, 480);
    head.playing = true;
    const auto genOffline = out.getHoldResetGeneration();
    run (*p, b, 0.1f, 1.0, n);
    CHECK (out.getHoldResetGeneration() == genOffline + 1);
    p->setPlayHead (nullptr);
}

TEST_CASE ("Host: processBlock does not allocate (all features on)")
{
    using CS = juce::AudioChannelSet;

    // The counter itself works (the replacement operator new is the one in use).
    allocationCount = 0;
    std::thread ([] {
        countAllocations = true;
        void* volatile probe = ::operator new (16); // a direct call: never elided, unlike a new-expression
        countAllocations = false;
        ::operator delete (probe);
    }).join();
    REQUIRE (allocationCount.load() == 1);

    for (const auto& set : { CS::stereo(), CS::create7point1point4(), CS::discreteChannels (64) })
    {
        auto p = makeProcessor();
        REQUIRE (p->setBusesLayout (layout (set, set)));
        auto s = p->meterSettings().get();
        s.truePeakInput = s.truePeakOutput = s.loudnessInput = s.loudnessOutput = true;
        s.resetHoldsOnPlayback = s.resetLoudnessOnPlayback = true;
        p->meterSettings().set (s);
        p->prepareToPlay (96000.0, 512);
        FakePlayHead head;
        p->setPlayHead (&head);

        juce::AudioBuffer<float> b (set.size(), 512);
        juce::MidiBuffer midi;
        long n = 0;
        allocationCount = 0;
        std::thread audio ([&] {
            countAllocations = true;
            for (int i = 0; i < 400; ++i)
            {
                head.playing = (i / 100) % 2 == 1; // play/stop edges
                if (i == 150) { p->getMeters().getEngine (1).requestLoudnessReset(); }
                if (i == 250) { p->getMeters().getEngine (0).setTruePeakEnabled (false); p->getMeters().getEngine (0).getLevel().setHistory (asx::meter::dsp::RmsHistory::Millisecond); }
                if (i % 50 == 0) // parameter changes: gain ramps and bypass crossfades in processBlock
                {
                    const asx::test::ScopedAllocationPause notCounted; // the change itself is the host's business
                    auto* g = p->params.getParameter ("inputGain");
                    g->setValueNotifyingHost (g->convertTo0to1 (static_cast<float> (i % 24 - 12)));
                    p->params.getParameter ("pluginBypass")->setValueNotifyingHost ((i / 50) % 2 == 0 ? 1.0f : 0.0f);
                }
                fill (b, 0.3f, n, 96000.0);
                p->processBlock (b, midi);
            }
            countAllocations = false;
        });
        audio.join();
        CHECK (allocationCount.load() == 0);
        p->setPlayHead (nullptr);
    }
}

TEST_CASE ("Host: meter engine is safe to read while the audio thread runs")
{
    // Intended for the TSan build: UI-style reads and setting changes race the audio thread.
    auto p = makeProcessor();
    p->setPlayConfigDetails (2, 2, 48000.0, 64);
    p->prepareToPlay (48000.0, 64);
    std::atomic<bool> done { false };
    std::thread audio ([&] {
        juce::AudioBuffer<float> b (2, 64);
        juce::MidiBuffer midi;
        long n = 0;
        for (int i = 0; i < 20000; ++i) { fill (b, 0.5f, n, 48000.0); p->processBlock (b, midi); }
        done = true;
    });
    int reads = 0;
    while (! done)
    {
        for (int m = 0; m < 2; ++m)
        {
            auto& e = p->getMeters().getEngine (m);
            (void) e.getLevel().takePeak (0);
            (void) e.takeTruePeak (1);
            (void) e.getLoudness();
            (void) e.takeMomentaryPeak();
            (void) e.getHoldResetGeneration();
            e.setTruePeakEnabled ((reads & 64) != 0);
            e.setLoudnessEnabled ((reads & 128) == 0);
            if ((reads & 255) == 0) e.requestLoudnessReset();
        }
        auto s = p->meterSettings().get();
        s.rmsWindowMs = (reads & 1) ? 100.0f : 400.0f;
        s.rmsHistory = (reads & 2) ? asx::meter::dsp::RmsHistory::Millisecond : asx::meter::dsp::RmsHistory::Exact;
        p->meterSettings().set (s);
        ++reads;
    }
    audio.join();
    CHECK (reads > 0);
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
    CHECK (a->editorState().get().width > asx::fw::state::EditorState {}.width);
    // The main window shows the plugin's name; ImGui saves it under its stable "###main" ID,
    // so renaming the plugin keeps the layout.
    CHECK (juce::String (asx::app::identity::mainWindowTitle()) == "SimpleMeter3###main");
    CHECK (juce::String (a->editorState().get().layout).contains ("[Window][###main]"));
    CHECK (juce::String (b->editorState().get().layout).contains ("[Window][###main]"));
}

TEST_CASE ("Host: visual check (SIMPLEMETER3_VISUAL=1 only)")
{
    // Opens one editor and feeds a 1 kHz sine at -6 dBFS (L) and -20 dBFS (R) for
    // (with SIMPLEMETER3_VISUAL_BURST, 0 dBFS for the first second)
    // SIMPLEMETER3_VISUAL_SECONDS (default 6) so a screenshot can be compared with the expected levels:
    // L peak -6.0 / RMS -9.0 dBFS, R peak -20.0 / RMS -23.0 dBFS.
    if (testEnv ("VISUAL") == nullptr || ! hasDisplay())
        return;

    auto p = makeProcessor();
    // SIMPLEMETER3_VISUAL_LAYOUT=714: a 7.1.4 bus (every channel gets the left signal).
    const bool surround = testEnv ("VISUAL_LAYOUT") != nullptr && std::strcmp (testEnv ("VISUAL_LAYOUT"), "714") == 0;
    if (surround)
        REQUIRE (p->setBusesLayout (layout (juce::AudioChannelSet::create7point1point4(), juce::AudioChannelSet::create7point1point4())));
    else
        p->setPlayConfigDetails (2, 2, 48000.0, 128);
    p->prepareToPlay (48000.0, 128);

    std::unique_ptr<juce::AudioProcessorEditor> editor;
    onMessageThread ([&] {
        editor.reset (openEditor (*p));
        editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar | juce::ComponentPeer::windowAppearsOnTaskbar);
        editor->setTopLeftPosition (100, 100);
        editor->setVisible (true);
    });

    // SIMPLEMETER3_RESIZE_STORM: 60 programmatic resizes (10 ms apart) after one second.
    if (testEnv ("RESIZE_STORM") != nullptr)
    {
        juce::Thread::sleep (1000);
        for (int i = 0; i < 60; ++i)
        {
            onMessageThread ([&] { editor->setSize (600 + (i % 20) * 15, 400 + (i % 20) * 12); });
            juce::Thread::sleep (10);
        }
    }
    const char* secondsEnv = testEnv ("VISUAL_SECONDS");
    const int seconds = secondsEnv != nullptr ? std::atoi (secondsEnv) : 6;
    juce::AudioBuffer<float> buffer (surround ? 12 : 2, 128);
    juce::MidiBuffer midi;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    long n = 0;
    // SIMPLEMETER3_VISUAL_BURST: the first second is at 0 dBFS, so the max holds read 0.00 until reset.
    const bool burstRequested = testEnv ("VISUAL_BURST") != nullptr;
    while (juce::Time::getMillisecondCounterHiRes() - start < seconds * 1000.0)
    {
        const bool burst = burstRequested && n < 48000;
        for (int i = 0; i < 128; ++i, ++n)
        {
            const float s = std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f * float (n % 48000) / 48000.0f);
            buffer.setSample (0, i, (burst ? 1.0f : 0.5011872f) * s);  // -6 dBFS
            buffer.setSample (1, i, (burst ? 1.0f : 0.1f) * s);        // -20 dBFS
            for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, 0.5011872f * s / static_cast<float> (ch));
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
        for (const auto& test : asx::test::registry())
        {
            if (filter != nullptr && std::strstr (test.name, filter) == nullptr)
                continue;
            ++run;
            asx::test::currentFailures() = 0;
            try { test.fn(); }
            catch (const asx::test::RequireFailed&) {}
            const bool ok = asx::test::currentFailures() == 0;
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
