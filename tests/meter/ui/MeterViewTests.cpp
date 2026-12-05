// GUI behaviour of MeterView, driven headlessly: a real ImGui + ImPlot context without a
// window or GPU (draw data is built but never rendered), with mouse input injected through
// ImGuiIO. Checks what the meter shows (MeterView::lastFrame()) and how it reacts to input.

#include "framework/TestHarness.h"
#include "framework/AllocationCounter.h"

#include <JuceHeader.h>

#include "meter/ChannelLayoutInfo.h"
#include "meter/MeterHoldState.h"
#include "meter/dsp/MeterEngine.h"
#include "third_party/imgui/imgui.h"
#include "third_party/imgui/imgui_internal.h"
#include "third_party/implot/implot.h"
#include "meter/MeterSettings.h"
#include "meter/ui/MeterView.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace
{
using asx::meter::dsp::kFloorDb;
using asx::meter::dsp::MeterEngine;
using asx::meter::LoudnessBar;
using asx::meter::MeterSettings;
using asx::meter::MeterHoldState;
using asx::meter::MeterView;

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;

/** ImGui + ImPlot contexts on the calling thread, with one host window holding a meter child. */
struct HeadlessUi
{
    static constexpr float kMeterWidth = 120.0f, kMeterHeight = 400.0f;
    static constexpr ImVec2 kMeterPos { 20.0f, 20.0f };

    ImGuiContext* imgui = nullptr;
    ImPlotContext* implot = nullptr;

    HeadlessUi()
    {
        imgui = ImGui::CreateContext();
        ImGui::SetCurrentContext (imgui);
        implot = ImPlot::CreateContext();
        ImPlot::SetCurrentContext (implot);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2 (400.0f, 500.0f);
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // atlas built on demand, never uploaded
        io.Fonts->AddFontDefault();
    }

    ~HeadlessUi()
    {
        ImPlot::DestroyContext (implot);
        ImGui::DestroyContext (imgui);
    }

    /** One frame of dt seconds; fn draws inside the meter's child window. */
    template <typename Fn>
    void frame (float dt, Fn&& fn)
    {
        ImGui::GetIO().DeltaTime = dt;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos (ImVec2 (0, 0));
        ImGui::SetNextWindowSize (ImGui::GetIO().DisplaySize);
        ImGui::Begin ("host", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        ImGui::SetCursorScreenPos (kMeterPos);
        if (ImGui::BeginChild ("meter", ImVec2 (kMeterWidth, kMeterHeight), ImGuiChildFlags_Borders,
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoResize))
            fn();
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();
    }

    static ImVec2 meterCentre() { return ImVec2 (kMeterPos.x + kMeterWidth * 0.5f, kMeterPos.y + kMeterHeight * 0.5f); }
};

/** A meter engine with its own audio feed (called on the test thread: it plays the audio thread). */
struct Feed
{
    MeterEngine engine;
    int channels;
    long n = 0;

    explicit Feed (int numChannels, bool truePeak = false, bool loudness = false) : channels (numChannels)
    {
        std::vector<float> weights (static_cast<size_t> (numChannels), 1.0f);
        engine.prepare (kFs, numChannels, weights.data());
        engine.setTruePeakEnabled (truePeak);
        engine.setLoudnessEnabled (loudness);
        silence (0.001); // applies the requests
    }

    /** `seconds` of a sine with the given amplitude, frequency and phase on every channel. */
    void sine (double seconds, float amplitude, double frequency = 997.0, double phase = 0.0)
    {
        const int total = static_cast<int> (seconds * kFs);
        std::vector<std::vector<float>> data (static_cast<size_t> (channels), std::vector<float> (static_cast<size_t> (total)));
        for (int i = 0; i < total; ++i, ++n)
        {
            const auto s = amplitude * static_cast<float> (std::sin (2.0 * kPi * frequency * static_cast<double> (n) / kFs + phase));
            for (auto& ch : data)
                ch[static_cast<size_t> (i)] = s;
        }
        process (data, total);
    }

    void silence (double seconds) { sine (seconds, 0.0f); }

    void process (std::vector<std::vector<float>>& data, int total)
    {
        std::vector<const float*> ptrs;
        for (int offset = 0; offset < total; offset += 256)
        {
            ptrs.clear();
            for (auto& ch : data)
                ptrs.push_back (ch.data() + offset);
            engine.process (ptrs.data(), channels, std::min (256, total - offset));
        }
    }
};

asx::meter::ChannelLayoutInfo namedLayout (int channels)
{
    asx::meter::ChannelLayoutInfo info;
    info.numChannels = channels;
    for (int ch = 0; ch < channels; ++ch)
    {
        const auto name = std::to_string (ch + 1);
        std::memcpy (info.names[static_cast<size_t> (ch)].data(), name.c_str(), name.size() + 1);
    }
    return info;
}

bool startsWith (const char* text, const char* prefix) { return std::strncmp (text, prefix, std::strlen (prefix)) == 0; }
bool contains (const char* text, const char* part) { return std::strstr (text, part) != nullptr; }

float gainDb (float gain) { return 20.0f * std::log10 (gain); }
} // namespace

//==============================================================================
TEST_CASE ("MeterView: peak source is sample peak or true peak (TP suffix)")
{
    HeadlessUi ui;
    MeterView view ("Test", false);
    MeterHoldState hold;
    MeterSettings settings;
    Feed feed (2);

    // fs/4 sine at 45 degrees: every sample is at 0.707 of the amplitude, the true peak is the amplitude.
    feed.sine (0.2, 0.5f, kFs / 4.0, kPi / 4.0);
    ui.frame (1.0f / 60.0f, [&] { (void) view.draw (feed.engine, hold, settings, 1.0f / 60.0f); });
    const auto& f = view.lastFrame();
    CHECK (! f.truePeak);
    CHECK_NEAR (f.peakDb[0], gainDb (0.5f * std::sqrt (0.5f)), 0.05);
    CHECK (! contains (f.rows[0].text, "TP"));

    feed.engine.setTruePeakEnabled (true);
    feed.sine (0.2, 0.5f, kFs / 4.0, kPi / 4.0);
    ui.frame (1.0f / 60.0f, [&] { (void) view.draw (feed.engine, hold, settings, 1.0f / 60.0f); });
    CHECK (f.truePeak);
    CHECK_NEAR (f.peakDb[0], gainDb (0.5f), 0.3);
    CHECK (contains (f.rows[0].text, "TP"));
}

TEST_CASE ("MeterView: loudness bar slot and M / S / I label; loudness off hides it")
{
    HeadlessUi ui;
    MeterView view ("Test", true);
    view.setLayout (namedLayout (2));
    MeterHoldState hold;
    MeterSettings settings;
    settings.showChannelLabels = true;
    Feed feed (2, false, true);
    feed.sine (3.5, 0.1f);

    auto draw = [&] { ui.frame (1.0f / 60.0f, [&] { (void) view.draw (feed.engine, hold, settings, 1.0f / 60.0f); }); };
    const auto& f = view.lastFrame();

    settings.loudnessBar = LoudnessBar::Off;
    draw();
    CHECK (f.slots == 2);
    CHECK (f.loudnessSlot == -1);

    const auto lufs = feed.engine.getLoudness();
    const std::pair<LoudnessBar, const char*> kinds[] = { { LoudnessBar::Momentary, "M" }, { LoudnessBar::ShortTerm, "S" }, { LoudnessBar::Integrated, "I" } };
    for (const auto& [kind, letter] : kinds)
    {
        settings.loudnessBar = kind;
        draw();
        CHECK (f.slots == 3);
        CHECK (f.loudnessSlot == 2);
        CHECK (std::strcmp (f.loudnessLabel, letter) == 0);
        CHECK (f.channelLabels);
        const float expected = kind == LoudnessBar::Momentary ? lufs.momentary : kind == LoudnessBar::ShortTerm ? lufs.shortTerm : lufs.integrated;
        CHECK_NEAR (f.loudnessDb, expected, 0.01);
        CHECK (f.loudnessBar > 0.0f);
    }

    // Loudness measurement off: no bar and no loudness readouts, whatever the settings say.
    feed.engine.setLoudnessEnabled (false);
    feed.silence (0.01);
    draw();
    CHECK (f.loudnessSlot == -1);
    CHECK (f.slots == 2);
    for (int r = 0; r < f.numRows; ++r)
        CHECK (! startsWith (f.rows[static_cast<size_t> (r)].text, "M") && ! startsWith (f.rows[static_cast<size_t> (r)].text, "I"));
}

TEST_CASE ("MeterView: readout rows follow the settings, in order")
{
    HeadlessUi ui;
    MeterView view ("Test", false);
    MeterHoldState hold;
    MeterSettings settings;
    Feed feed (2, true, true);
    feed.sine (4.0, 0.1f);

    settings.showRange = true;
    settings.showLoudnessMax = true;
    ui.frame (1.0f / 60.0f, [&] { (void) view.draw (feed.engine, hold, settings, 1.0f / 60.0f); });
    const auto& f = view.lastFrame();
    REQUIRE (f.numRows == 6);
    CHECK (contains (f.rows[0].text, "TP"));                                  // peak
    CHECK (! contains (f.rows[1].text, "TP") && ! startsWith (f.rows[1].text, "M")); // RMS
    CHECK (startsWith (f.rows[2].text, "M ") && contains (f.rows[2].text, "("));  // with max
    CHECK (startsWith (f.rows[3].text, "S ") && contains (f.rows[3].text, "("));
    CHECK (startsWith (f.rows[4].text, "I ") && ! contains (f.rows[4].text, "("));
    CHECK (startsWith (f.rows[5].text, "LRA"));

    settings.showPeakReadout = settings.showRmsReadout = settings.showMomentary = settings.showShortTerm = false;
    settings.showRange = false;
    ui.frame (1.0f / 60.0f, [&] { (void) view.draw (feed.engine, hold, settings, 1.0f / 60.0f); });
    REQUIRE (f.numRows == 1);
    CHECK (startsWith (f.rows[0].text, "I "));
    CHECK (! f.perChannelReadouts); // nothing to show per channel without peak / RMS
}

TEST_CASE ("MeterView: hold lines hold, fall, stay (Inf) or are off; frame-rate independent")
{
    // A -6 dBFS burst, then silence. Peak hold 1 s: held for 1 s, then falls.
    auto run = [] (float fps, float holdSeconds, float seconds, MeterView::Frame& out)
    {
        HeadlessUi ui;
        MeterView view ("Test", false);
        MeterHoldState hold;
        MeterSettings settings;
        settings.holdPeak = holdSeconds != 0.0f;
        settings.holdSeconds = holdSeconds != 0.0f ? holdSeconds : 2.0f;
        Feed feed (1);
        feed.sine (0.05, 0.5011872f);
        const float dt = 1.0f / fps;
        for (float t = 0.0f; t < seconds; t += dt)
        {
            ui.frame (dt, [&] { (void) view.draw (feed.engine, hold, settings, dt); });
            feed.silence (dt);
        }
        out = view.lastFrame();
    };

    MeterView::Frame f;
    run (60.0f, 1.0f, 0.9f, f);
    CHECK_NEAR (f.peakHoldDb[0], -6.0, 0.1);     // still held
    run (60.0f, 1.0f, 1.5f, f);
    CHECK (f.peakHoldDb[0] < -6.5f);              // falling
    run (60.0f, MeterSettings::kHoldInfinite, 5.0f, f);
    CHECK_NEAR (f.peakHoldDb[0], -6.0, 0.1);     // infinite: until reset
    run (60.0f, 0.0f, 0.2f, f);
    CHECK (f.peakHoldDb[0] == kFloorDb);         // hold off

    // Same time span at 30 and 144 fps: the same bar and hold positions.
    MeterView::Frame slow, fast;
    run (30.0f, 1.0f, 1.6f, slow);
    run (144.0f, 1.0f, 1.6f, fast);
    CHECK_NEAR (slow.peakHoldDb[0], fast.peakHoldDb[0], 0.4);
    CHECK_NEAR (slow.peakBars[0], fast.peakBars[0], 0.01);
}

TEST_CASE ("MeterView: playback reset from the audio side clears the holds and maxima")
{
    HeadlessUi ui;
    MeterView view ("Test", false);
    MeterHoldState hold;
    MeterSettings settings;
    Feed feed (2);
    feed.sine (0.1, 1.0f);
    ui.frame (0.016f, [&] { (void) view.draw (feed.engine, hold, settings, 0.016f); });
    CHECK_NEAR (hold.maxPeakDb, 0.0, 0.05);

    feed.sine (0.1, 0.1f);
    feed.engine.resetHolds(); // what processBlock does on a playback start
    feed.sine (0.1, 0.1f);
    ui.frame (0.016f, [&] { (void) view.draw (feed.engine, hold, settings, 0.016f); });
    CHECK_NEAR (hold.maxPeakDb, -20.0, 0.1);
    CHECK (view.lastFrame().peakHoldDb[0] < -19.0f);
}

TEST_CASE ("MeterView: click asks for a hold reset; right-click menu for a loudness reset")
{
    // The view reports the request; the editor applies it to both meters (resetAllHolds /
    // resetAllLoudness), so a click on either meter resets both.
    HeadlessUi ui;
    MeterView view ("Test", false);
    MeterHoldState hold;
    MeterSettings settings;
    Feed feed (2, false, true);
    feed.sine (0.5, 1.0f);

    MeterView::Action action = MeterView::Action::None;
    auto draw = [&]
    {
        ui.frame (0.016f, [&] {
            if (const auto a = view.draw (feed.engine, hold, settings, 0.016f); a != MeterView::Action::None)
                action = a;
        });
    };
    ImGuiIO& io = ImGui::GetIO();
    draw();
    CHECK (action == MeterView::Action::None);

    // Hover, press, release.
    io.AddMousePosEvent (HeadlessUi::meterCentre().x, HeadlessUi::meterCentre().y);
    draw();
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, true);
    draw();
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, false);
    draw();
    CHECK (action == MeterView::Action::ResetHolds);
    CHECK_NEAR (hold.maxPeakDb, 0.0, 0.05); // the view itself leaves the holds to the editor

    // Right-click opens the menu; "Reset Loudness" is its second item.
    action = MeterView::Action::None;
    io.AddMouseButtonEvent (ImGuiMouseButton_Right, true);
    draw();
    io.AddMouseButtonEvent (ImGuiMouseButton_Right, false);
    draw();
    ImGuiContext& g = *ImGui::GetCurrentContext();
    REQUIRE (g.OpenPopupStack.Size == 1);
    ImGuiWindow* menu = g.OpenPopupStack[0].Window;
    REQUIRE (menu != nullptr);
    const ImGuiStyle& style = ImGui::GetStyle();
    const float itemHeight = ImGui::GetFontSize() + style.ItemSpacing.y;
    io.AddMousePosEvent (menu->Pos.x + style.WindowPadding.x + 10.0f, menu->Pos.y + style.WindowPadding.y + itemHeight * 1.5f);
    draw();
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, true);
    draw();
    io.AddMouseButtonEvent (ImGuiMouseButton_Left, false);
    draw();
    CHECK (g.OpenPopupStack.Size == 0);
    CHECK (action == MeterView::Action::ResetLoudness);
}

TEST_CASE ("MeterView: per-channel readouts and channel labels only when they fit")
{
    HeadlessUi ui;
    MeterSettings settings;
    settings.showChannelLabels = true;

    for (const int channels : { 2, 64 })
    {
        MeterView view ("Test", false);
        view.setLayout (namedLayout (channels));
        MeterHoldState hold;
        Feed feed (channels);
        feed.sine (0.5, 0.5f); // longer than the 300 ms RMS window
        ui.frame (0.016f, [&] { (void) view.draw (feed.engine, hold, settings, 0.016f); });
        const auto& f = view.lastFrame();
        CHECK (f.numChannels == channels);
        CHECK (f.perChannelReadouts == (channels == 2));
        CHECK (f.channelLabels == (channels == 2));
        CHECK_NEAR (f.rmsDb[static_cast<size_t> (channels - 1)], gainDb (0.5f) - 3.01f, 0.05);
    }
}

TEST_CASE ("MeterView: scale value size changes the dB values only, not the readouts")
{
    HeadlessUi ui;
    MeterView view ("Test", false);
    MeterHoldState hold;
    MeterSettings settings;
    Feed feed (2);
    feed.sine (0.1, 0.5f);
    const auto& f = view.lastFrame();

    ui.frame (0.016f, [&] { (void) view.draw (feed.engine, hold, settings, 0.016f); });
    const float axis100 = f.axisTextSize, readout100 = f.readoutTextSize;
    CHECK (axis100 > 0.0f && readout100 > 0.0f);

    settings.scaleTextPercent = 150.0f;
    ui.frame (0.016f, [&] { (void) view.draw (feed.engine, hold, settings, 0.016f); });
    CHECK_NEAR (f.axisTextSize, axis100 * 1.5f, 1.0);
    CHECK_NEAR (f.readoutTextSize, readout100, 0.01);
}

TEST_CASE ("MeterView: draw does not allocate once running")
{
    HeadlessUi ui;
    MeterView view ("Test", false);
    view.setLayout (namedLayout (12));
    MeterHoldState hold;
    MeterSettings settings;
    settings.showChannelLabels = settings.showRange = settings.showLoudnessMax = true;
    settings.holdRms = true;
    settings.loudnessBar = LoudnessBar::Momentary;
    Feed feed (12, true, true);

    long allocations = 0;
    for (int i = 0; i < 120; ++i)
    {
        feed.sine (0.016, 0.3f + 0.2f * static_cast<float> (i % 7) / 7.0f);
        ui.frame (0.016f, [&] {
            if (i < 20) // warm-up: scale and labels are built on the first frames
            {
                (void) view.draw (feed.engine, hold, settings, 0.016f);
                return;
            }
            const asx::test::ScopedAllocationCount count;
            (void) view.draw (feed.engine, hold, settings, 0.016f);
            allocations += count.count();
        });
    }
    CHECK (allocations == 0);
}
