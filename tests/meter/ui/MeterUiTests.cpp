// MeterUi: both meters, driven headlessly with a real MeterSection.

#include "framework/TestHarness.h"
#include "framework/HeadlessImGui.h"

#include <JuceHeader.h>

#include "meter/MeterSection.h"
#include "meter/MeterSettings.h"
#include "meter/ui/MeterUi.h"

#include <cmath>
#include <vector>

namespace
{
using asx::meter::MeterAction;
using asx::meter::MeterSection;
using asx::meter::MeterSettings;
using asx::meter::MeterUi;

constexpr ImVec2 kMeterSize { 120.0f, 400.0f };

/** Feeds both meters `seconds` of a 997 Hz sine (stereo, same signal in and out). */
void feed (MeterSection& meters, double seconds, float amplitude)
{
    juce::AudioBuffer<float> buffer (2, 480);
    static long n = 0;
    for (long block = 0; block < static_cast<long> (seconds * 100.0); ++block)
    {
        for (int i = 0; i < 480; ++i, ++n)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample (ch, i, amplitude * static_cast<float> (std::sin (2.0 * 3.14159265358979 * 997.0 * static_cast<double> (n) / 48000.0)));
        meters.handleTransport (nullptr);
        meters.processInput (buffer, 2);
        meters.processOutput (buffer, 2);
    }
}

struct Fixture
{
    MeterSection meters;
    MeterSettings settings;
    asx::test::HeadlessImGui gui { ImVec2 (400.0f, 500.0f) };

    Fixture()
    {
        meters.prepare (48000.0, juce::AudioChannelSet::stereo(), 2, 2);
        meters.applySettings (settings);
        feed (meters, 0.01, 0.0f); // applies the settings on the audio side
    }

    /** Both meters side by side, as in the editor. */
    void draw (MeterUi& ui)
    {
        gui.frame (0.016f, [&] {
            ui.drawMeter (MeterSection::input, kMeterSize, settings);
            ImGui::SameLine();
            ui.drawMeter (MeterSection::output, kMeterSize, settings);
        });
    }
};
} // namespace

TEST_CASE ("MeterUi: a click on either meter resets the holds of both")
{
    Fixture f;
    MeterUi ui (f.meters);
    feed (f.meters, 0.2, 1.0f);
    f.draw (ui);
    CHECK_NEAR (f.meters.getHoldState (MeterSection::input).maxPeakDb, 0.0, 0.05);
    CHECK_NEAR (f.meters.getHoldState (MeterSection::output).maxPeakDb, 0.0, 0.05);

    feed (f.meters, 0.2, 0.1f);
    const float inputMeterX = ImGui::GetStyle().WindowPadding.x + kMeterSize.x * 0.5f;
    f.gui.click (ImVec2 (inputMeterX, 200.0f), ImGuiMouseButton_Left, [&] {
        ui.drawMeter (MeterSection::input, kMeterSize, f.settings);
        ImGui::SameLine();
        ui.drawMeter (MeterSection::output, kMeterSize, f.settings);
    });
    // Reset: the maxima restart from what arrives after the click (nothing here).
    CHECK (f.meters.getHoldState (MeterSection::input).maxPeakDb < -19.0f);
    CHECK (f.meters.getHoldState (MeterSection::output).maxPeakDb < -19.0f); // the other meter too
}

TEST_CASE ("MeterUi: a loudness reset restarts both meters")
{
    Fixture f;
    MeterUi ui (f.meters);
    f.settings.loudnessInput = f.settings.loudnessOutput = true;
    f.meters.applySettings (f.settings);
    feed (f.meters, 1.0, 0.5f);
    CHECK (std::isfinite (f.meters.getEngine (MeterSection::input).getLoudness().integrated));
    CHECK (std::isfinite (f.meters.getEngine (MeterSection::output).getLoudness().integrated));

    ui.apply (MeterAction::ResetLoudness); // what the menu, the right-click menu and the dialog send
    feed (f.meters, 0.01, 0.5f);          // applied by the audio thread
    CHECK (! std::isfinite (f.meters.getEngine (MeterSection::input).getLoudness().integrated));
    CHECK (! std::isfinite (f.meters.getEngine (MeterSection::output).getLoudness().integrated));
}

TEST_CASE ("MeterSection: playback start resets as the settings say, for both meters")
{
    struct Head final : juce::AudioPlayHead
    {
        bool playing = false;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (playing);
            return info;
        }
    } head;

    MeterSection meters;
    meters.prepare (48000.0, juce::AudioChannelSet::stereo(), 2, 2);
    MeterSettings s;
    s.resetHoldsOnPlayback = true;
    meters.applySettings (s);

    const auto in0 = meters.getEngine (MeterSection::input).getHoldResetGeneration();
    const auto out0 = meters.getEngine (MeterSection::output).getHoldResetGeneration();
    meters.handleTransport (&head);
    head.playing = true;
    meters.handleTransport (&head);
    meters.handleTransport (&head); // still playing: no second reset
    CHECK (meters.getEngine (MeterSection::input).getHoldResetGeneration() == in0 + 1);
    CHECK (meters.getEngine (MeterSection::output).getHoldResetGeneration() == out0 + 1);
}
