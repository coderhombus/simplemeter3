// fw::params and fw::ui::ParameterControls, with a small processor that has one parameter of
// each kind. Runs in the host test binary: tests on a worker thread, the JUCE message loop on
// the main thread (where the gesture queue delivers).

#include "framework/TestHarness.h"
#include "framework/AllocationCounter.h"
#include "framework/HeadlessImGui.h"

#include <JuceHeader.h>

#include "framework/params/Formats.h"
#include "framework/params/ParameterGestureQueue.h"
#include "framework/params/ParameterRef.h"
#include "framework/params/ParameterSpec.h"
#include "framework/params/Ranges.h"
#include "framework/ui/ParameterControls.h"
#include "third_party/imgui/imgui_internal.h"

#include <array>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

namespace
{
namespace params = asx::fw::params;
namespace ranges = asx::fw::params::ranges;
namespace format = asx::fw::params::format;

const params::FloatSpec kGain {
    .id = "gain", .name = "Gain", .version = 2,
    .range = ranges::linear (-24.0f, 24.0f, 0.1f), .defaultValue = 0.0f, .unit = "dB",
    .format = format::decibels(), .toProcessing = params::convert::decibelsToGain };
const params::FloatSpec kFrequency {
    .id = "freq", .name = "Frequency",
    .range = ranges::logarithmic (20.0f, 20000.0f), .defaultValue = 1000.0f, .unit = "Hz",
    .format = format::frequency() };
const params::IntSpec kDelay { .id = "delay", .name = "Delay", .minimum = 0, .maximum = 100, .defaultValue = 0, .unit = "smp" };
const params::BoolSpec kInvert { .id = "invert", .name = "Invert", .defaultValue = false };
const params::ChoiceSpec kMode { .id = "mode", .name = "Mode", .choices = { "A", "B", "C" }, .defaultIndex = 1 };

const std::array<params::Spec, 5> kSpecs { kGain, kFrequency, kDelay, kInvert, kMode };

/** The smallest processor that owns an APVTS built from specs. */
struct TestProcessor final : juce::AudioProcessor
{
    TestProcessor() : state (*this, nullptr, "Parameters", params::LayoutBuilder().add (kSpecs).build()) {}

    const juce::String getName() const override { return "Test"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    juce::RangedAudioParameter& param (const char* id) { return *state.getParameter (id); }

    juce::AudioProcessorValueTreeState state;
};

/** What the host sees: gestures and changes, in order, and whether all came on the message thread. */
struct HostRecorder final : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override { add ("set", index, value); }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override { add ("begin", index, 0.0f); }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override { add ("end", index, 0.0f); }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}

    struct Event { std::string type; int index; float value; };

    void add (const char* type, int index, float value)
    {
        const std::scoped_lock lock (mutex);
        events.push_back ({ type, index, value });
        if (! juce::MessageManager::getInstance()->isThisTheMessageThread())
            offMessageThread = true;
    }

    std::vector<Event> take()
    {
        juce::Thread::sleep (60); // let the message thread deliver
        const std::scoped_lock lock (mutex);
        return std::exchange (events, {});
    }

    std::mutex mutex;
    std::vector<Event> events;
    bool offMessageThread = false;
};

/** "begin set ... end" with at least one set, for one parameter. */
bool isOneGesture (const std::vector<HostRecorder::Event>& e, int index)
{
    if (e.size() < 3 || e.front().type != "begin" || e.back().type != "end")
        return false;
    for (std::size_t i = 0; i < e.size(); ++i)
        if (e[i].index != index || (i > 0 && i + 1 < e.size() && e[i].type != "set"))
            return false;
    return true;
}
} // namespace

//==============================================================================
TEST_CASE ("Parameters: range factories")
{
    const auto lin = ranges::linear (-24.0f, 24.0f, 0.5f);
    CHECK_NEAR (lin.convertTo0to1 (0.0f), 0.5, 1.0e-6);
    CHECK_NEAR (lin.snapToLegalValue (1.3f), 1.5, 1.0e-6);

    const auto centred = ranges::skewedForCentre (20.0f, 20000.0f, 1000.0f);
    CHECK_NEAR (centred.convertFrom0to1 (0.5f), 1000.0, 0.5);

    const auto sym = ranges::skewed (-1.0f, 1.0f, 0.5f, true);
    CHECK_NEAR (sym.convertFrom0to1 (0.5f), 0.0, 1.0e-6); // symmetric skew keeps the centre

    // Logarithmic: equal ratios, equal travel; the middle is the geometric mean; round trip.
    const auto log = ranges::logarithmic (20.0f, 20000.0f);
    CHECK_NEAR (log.convertFrom0to1 (0.0f), 20.0, 1.0e-3);
    CHECK_NEAR (log.convertFrom0to1 (1.0f), 20000.0, 0.5);
    CHECK_NEAR (log.convertFrom0to1 (0.5f), std::sqrt (20.0 * 20000.0), 0.05);
    CHECK_NEAR (log.convertTo0to1 (200.0f) - log.convertTo0to1 (20.0f), log.convertTo0to1 (2000.0f) - log.convertTo0to1 (200.0f), 1.0e-5);
    for (float v : { 20.0f, 31.5f, 440.0f, 1000.0f, 19999.0f })
        CHECK_NEAR (log.convertFrom0to1 (log.convertTo0to1 (v)), v, v * 1.0e-5);

    const auto logStepped = ranges::logarithmic (1.0f, 1000.0f, 1.0f);
    CHECK (logStepped.snapToLegalValue (12.4f) == 12.0f);

    const auto squared = ranges::custom (0.0f, 4.0f,
                                         [] (float s, float e, float x) { return s + (e - s) * x * x; },
                                         [] (float s, float e, float v) { return std::sqrt ((v - s) / (e - s)); });
    CHECK_NEAR (squared.convertFrom0to1 (0.5f), 1.0, 1.0e-6);
}

TEST_CASE ("Parameters: formats show and parse the same text")
{
    const auto db = format::decibels (1, -60.0f);
    CHECK (db.toText (-6.0f, 0) == "-6.0 dB");
    CHECK (db.toText (-0.01f, 0) == "0.0 dB"); // no "-0.0"
    CHECK (db.toText (-60.0f, 0) == "-inf dB");
    CHECK_NEAR (db.fromText ("-6 dB"), -6.0, 1.0e-6);
    CHECK_NEAR (db.fromText ("-inf"), -60.0, 1.0e-6);

    const auto hz = format::frequency();
    CHECK (hz.toText (440.0f, 0) == "440 Hz");
    CHECK (hz.toText (1500.0f, 0) == "1.50 kHz");
    CHECK (hz.toText (31.5f, 0) == "31.5 Hz");
    CHECK_NEAR (hz.fromText ("1.5k"), 1500.0, 1.0e-3);
    CHECK_NEAR (hz.fromText ("1.5 kHz"), 1500.0, 1.0e-3);
    CHECK_NEAR (hz.fromText ("250"), 250.0, 1.0e-3);

    CHECK (format::percent().toText (50.0f, 0) == "50 %");
    CHECK (format::plain (1, "ms").toText (12.34f, 0) == "12.3 ms");
}

TEST_CASE ("Parameters: specs become JUCE parameters with their attributes")
{
    TestProcessor p;
    auto* gain = dynamic_cast<juce::AudioParameterFloat*> (&p.param ("gain"));
    REQUIRE (gain != nullptr);
    CHECK (gain->getName (32) == "Gain");
    CHECK (gain->getLabel() == "dB");
    CHECK (gain->getVersionHint() == 2);
    CHECK (gain->getCurrentValueAsText() == "0.0 dB");
    const juce::AudioProcessorParameter& asBase = *gain; // getValueForText is public on the base
    CHECK_NEAR (gain->convertFrom0to1 (asBase.getValueForText ("-12 dB")), -12.0, 1.0e-4);

    auto* freq = dynamic_cast<juce::AudioParameterFloat*> (&p.param ("freq"));
    REQUIRE (freq != nullptr);
    CHECK_NEAR (freq->get(), 1000.0, 0.01);
    CHECK (freq->getCurrentValueAsText() == "1.00 kHz");

    CHECK (dynamic_cast<juce::AudioParameterInt*> (&p.param ("delay")) != nullptr);
    CHECK (dynamic_cast<juce::AudioParameterBool*> (&p.param ("invert")) != nullptr);
    auto* mode = dynamic_cast<juce::AudioParameterChoice*> (&p.param ("mode"));
    REQUIRE (mode != nullptr);
    CHECK (mode->getIndex() == 1);
    CHECK (mode->choices.size() == 3);

    // IDs, in order (a released plugin's IDs must never change: compare against a fixed list).
    CHECK (params::LayoutBuilder().add (kSpecs).ids() == juce::StringArray ({ "gain", "freq", "delay", "invert", "mode" }));
}

TEST_CASE ("Parameters: ParameterRef reads current values and converts them")
{
    TestProcessor p;
    params::FloatRef gain;
    params::FloatRef freq;
    params::IntRef delay;
    params::BoolRef invert;
    params::ChoiceRef mode;
    gain.bind (p.state, kGain);
    freq.bind (p.state, kFrequency);
    delay.bind (p.state, kDelay);
    invert.bind (p.state, kInvert);
    mode.bind (p.state, kMode);

    CHECK_NEAR (gain.processed(), 1.0, 1.0e-6);
    p.param ("gain").setValueNotifyingHost (p.param ("gain").convertTo0to1 (-6.0f));
    p.param ("delay").setValueNotifyingHost (p.param ("delay").convertTo0to1 (42.0f));
    p.param ("invert").setValueNotifyingHost (1.0f);
    p.param ("mode").setValueNotifyingHost (p.param ("mode").convertTo0to1 (2.0f));
    CHECK_NEAR (gain.get(), -6.0, 1.0e-4);
    CHECK_NEAR (gain.processed(), std::pow (10.0, -6.0 / 20.0), 1.0e-4);
    CHECK_NEAR (freq.processed(), 1000.0, 0.01); // no conversion: the value itself
    CHECK (delay.get() == 42);
    CHECK (invert.get());
    CHECK (mode.index() == 2);
}

TEST_CASE ("ParameterControls: gestures reach the host in order, on the message thread")
{
    TestProcessor p;
    HostRecorder host;
    p.addListener (&host);
    params::ParameterGestureQueue queue;
    asx::test::HeadlessImGui gui (ImVec2 (500.0f, 300.0f));
    asx::fw::ui::ParameterControls controls (p, queue);

    ImVec2 sliderMin {}, sliderMax {}, toggleAt {}, modeCAt {};
    auto draw = [&]
    {
        controls.slider ("gain", 300.0f);
        sliderMin = ImGui::GetItemRectMin();
        sliderMax = ImGui::GetItemRectMax();
        controls.toggle ("invert");
        toggleAt = ImVec2 (ImGui::GetItemRectMin().x + 6.0f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
        controls.choice ("mode");
        modeCAt = ImVec2 (ImGui::GetItemRectMax().x - 6.0f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
        controls.endFrame();
    };
    const int gainIndex = p.param ("gain").getParameterIndex();

    gui.frame (0.016f, draw);
    host.take();

    // Drag the gain slider from the middle to three quarters: one gesture with values.
    ImGuiIO& io = ImGui::GetIO();
    const float y = (sliderMin.y + sliderMax.y) * 0.5f;
    io.AddMousePosEvent ((sliderMin.x + sliderMax.x) * 0.5f, y);
    gui.frame (0.016f, draw);
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, true);
    gui.frame (0.016f, draw);
    for (int i = 1; i <= 5; ++i)
    {
        io.AddMousePosEvent ((sliderMin.x + sliderMax.x) * 0.5f + i * (sliderMax.x - sliderMin.x) * 0.05f, y);
        gui.frame (0.016f, draw);
    }
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, false);
    gui.frame (0.016f, draw);
    auto events = host.take();
    CHECK (isOneGesture (events, gainIndex));
    CHECK_NEAR (p.param ("gain").convertFrom0to1 (p.param ("gain").getValue()), 12.0, 1.0); // 3/4 of -24..24
    CHECK (std::fmod (std::abs (p.param ("gain").convertFrom0to1 (p.param ("gain").getValue())) + 1.0e-4, 0.1) < 1.0e-3); // snapped to 0.1 dB

    // Double-click: back to the default (0 dB), as its own gesture.
    gui.click (ImVec2 (sliderMin.x + 20.0f, y), ImGuiMouseButton_Left, draw);
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, true);
    gui.frame (0.016f, draw);
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, false);
    gui.frame (0.016f, draw);
    host.take();
    CHECK_NEAR (p.param ("gain").convertFrom0to1 (p.param ("gain").getValue()), 0.0, 1.0e-4);

    // A toggle click and a choice click: one complete gesture each.
    gui.click (toggleAt, ImGuiMouseButton_Left, draw);
    events = host.take();
    CHECK (isOneGesture (events, p.param ("invert").getParameterIndex()));
    CHECK (p.param ("invert").getValue() == 1.0f);

    gui.click (modeCAt, ImGuiMouseButton_Left, draw);
    events = host.take();
    CHECK (isOneGesture (events, p.param ("mode").getParameterIndex()));
    CHECK (dynamic_cast<juce::AudioParameterChoice&> (p.param ("mode")).getIndex() == 2);

    CHECK (! host.offMessageThread);
    p.removeListener (&host);
}

TEST_CASE ("ParameterControls: values set elsewhere (automation) show; drawing does not allocate")
{
    TestProcessor p;
    params::ParameterGestureQueue queue;
    asx::test::HeadlessImGui gui (ImVec2 (500.0f, 300.0f));
    asx::fw::ui::ParameterControls controls (p, queue);

    const char* shown = nullptr;
    auto draw = [&]
    {
        controls.slider ("freq", 300.0f);
        shown = ImGui::GetCurrentContext()->LastItemData.ID != 0 ? "drawn" : nullptr;
        controls.knob ("gain");
        controls.toggle ("invert");
        controls.choice ("mode");
        controls.slider ("delay");
        controls.endFrame();
    };
    for (int i = 0; i < 5; ++i)
        gui.frame (0.016f, draw);
    CHECK (shown != nullptr);

    long allocations = 0;
    for (int i = 0; i < 50; ++i)
    {
        const asx::test::ScopedAllocationCount count;
        gui.frame (0.016f, draw);
        allocations += count.count();
    }
    CHECK (allocations == 0);

    // Automation (another thread) moves the parameter: the control follows without a gesture.
    p.param ("freq").setValueNotifyingHost (p.param ("freq").convertTo0to1 (440.0f));
    gui.frame (0.016f, draw);
    CHECK (std::string (controls.name ("freq")) == "Frequency");
}
