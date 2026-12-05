#include "MeterSettingsDialog.h"

#include "framework/ui/Scoped.h"
#include "framework/ui/Widgets.h"
#include "meter/MeterSection.h"
#include "third_party/imgui/imgui.h"

#include <cfloat>
#include <cmath>
#include <iterator>
#include <utility>

namespace asx::meter
{
namespace
{
using fw::ui::checkbox;
using fw::ui::itemTooltip;
using fw::ui::SettingsForm;
using fw::ui::valueContextMenu;
using dsp::LevelMeter;
using dsp::MeterRange;

constexpr const char* kDialogName = "Meter Settings";

/** x (window-local) where a control of this width must start to end at the right edge. */
float rightAlignedX (float controlWidth)
{
    return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - controlWidth;
}

/** Hold-time choice over MeterSettings::kHoldChoices. */
bool holdChoice (SettingsForm& form, const char* title, float& seconds)
{
    static constexpr const char* kLabels[] = { "0.5 s", "1 s", "2 s", "3 s", "5 s", "10 s", "Inf" };
    static_assert (std::size (kLabels) == std::size (MeterSettings::kHoldChoices));
    int index = 0;
    for (int i = 0; i < static_cast<int> (std::size (kLabels)); ++i)
        if (MeterSettings::kHoldChoices[i] == seconds)
            index = i;
    if (! form.choice (title, index, kLabels, static_cast<int> (std::size (kLabels))))
        return false;
    seconds = MeterSettings::kHoldChoices[index];
    return true;
}

/** Choice over an enum whose values are 0..n-1. */
template <typename Enum>
bool enumChoice (SettingsForm& form, const char* title, Enum& value, const char* const* labels, int numLabels)
{
    int index = static_cast<int> (value);
    if (! form.choice (title, index, labels, numLabels))
        return false;
    value = static_cast<Enum> (index);
    return true;
}
} // namespace

//==============================================================================
MeterAction MeterSettingsDialog::draw (Edit& edit, const MeterSection& meters)
{
    if (std::exchange (openRequested, false))
        ImGui::OpenPopup (kDialogName);

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos (viewport->GetCenter(), ImGuiCond_Appearing, ImVec2 (0.5f, 0.5f));
    // Fixed width (height follows the content): the dialog doesn't change width when switching tabs.
    const float dialogWidth = ImGui::GetFontSize() * 28.0f;
    ImGui::SetNextWindowSizeConstraints (ImVec2 (dialogWidth, 0.0f), ImVec2 (dialogWidth, FLT_MAX));

    // A regular (non-modal) popup: a click anywhere outside closes it, like a menu. ImGui
    // closes it at the end of the frame in which the click happened, and during that frame the
    // windows underneath are not hoverable, so the dismissing click never reaches the meters.
    const fw::ui::Popup popup (kDialogName, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    if (! popup)
        return MeterAction::None;

    // Title row: name on the left, "Reset All" on the right.
    {
        const char* resetAll = "Reset All";
        const float x = rightAlignedX (ImGui::CalcTextSize (resetAll).x + 2.0f * ImGui::GetStyle().FramePadding.x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted (kDialogName);
        ImGui::SameLine (x);
        if (ImGui::Button (resetAll))
        {
            edit.value.resetMeterSettings();
            edit.changed = true;
        }
        itemTooltip ("Resets every setting on every tab of this dialog");
    }
    ImGui::Separator();

    // One form for every tab, so the controls line up across tabs.
    SettingsForm form ("##meterSettingsForm");

    auto action = MeterAction::None;
    auto activeTab = SettingsGroup::Display;

    // Tabs in alphabetical order.
    if (ImGui::BeginTabBar ("##meterSettingsTabs"))
    {
        auto tab = [&] (const char* name, SettingsGroup group, auto&& drawTab)
        {
            if (! ImGui::BeginTabItem (name))
                return;
            activeTab = group;
            drawTab();
            ImGui::EndTabItem();
        };
        tab ("Display",     SettingsGroup::Display,     [&] { drawDisplayTab (edit, form); });
        tab ("Holds",       SettingsGroup::Holds,       [&] { drawHoldsTab (edit, form); });
        tab ("Measurement", SettingsGroup::Measurement, [&] { drawMeasurementTab (edit, form, meters); });
        tab ("Playback",    SettingsGroup::Playback,    [&] { action = drawPlaybackTab (edit); });
        tab ("Readouts",    SettingsGroup::Readouts,    [&] { drawReadoutsTab (edit, form); });
        tab ("Scale",       SettingsGroup::Scale,       [&] { drawScaleTab (edit, form); });
        ImGui::EndTabBar();
    }

    ImGui::Spacing();
    ImGui::Separator();

    if (ImGui::Button ("Reset to Defaults"))
    {
        edit.value.resetGroup (activeTab);
        edit.changed = true;
    }
    itemTooltip ("Resets the settings on this tab");
    ImGui::SameLine();
    // Escape closes the dialog unless it is cancelling a typed value or a context menu is open.
    if (ImGui::Button ("Close") || (ImGui::IsWindowFocused() && ! ImGui::IsAnyItemActive() && ImGui::IsKeyPressed (ImGuiKey_Escape, false)))
        ImGui::CloseCurrentPopup();

    return action;
}

//==============================================================================
void MeterSettingsDialog::drawDisplayTab (Edit& edit, SettingsForm& form)
{
    auto& s = edit.value;
    static constexpr const char* kRates[] = { "Display", "30", "60", "120" };
    static_assert (std::size (kRates) == std::size (MeterSettings::kFrameRateChoices));
    int rate = 0;
    for (int i = 0; i < static_cast<int> (std::size (kRates)); ++i)
        if (MeterSettings::kFrameRateChoices[i] == s.frameRateCap)
            rate = i;
    if (edit.track (form.choice ("Frame rate (fps)", rate, kRates, static_cast<int> (std::size (kRates)))))
        s.frameRateCap = MeterSettings::kFrameRateChoices[rate];
    itemTooltip ("Limits how often the meters are redrawn, to save CPU/GPU.\n"
                 "Display: every screen refresh (a cap above the display's\n"
                 "refresh rate has no effect). Readings are not affected:\n"
                 "peaks between frames are kept and holds are timed in seconds.");
}

void MeterSettingsDialog::drawHoldsTab (Edit& edit, SettingsForm& form)
{
    auto& s = edit.value;
    ImGui::SeparatorText ("Hold indicators");
    edit.track (checkbox ("Peak", s.holdPeak, "Line at the recent peak"));
    ImGui::SameLine();
    edit.track (checkbox ("RMS", s.holdRms, "Line at the recent RMS"));
    ImGui::SameLine();
    edit.track (checkbox ("Loudness bar", s.holdLoudness, "Line at the recent loudness bar maximum"));

    if (! s.independentHolds)
    {
        edit.track (holdChoice (form, "Hold time", s.holdSeconds));
        itemTooltip ("How long a hold line stays before it falls.\nInf: until reset (click the meter).");
    }

    if (edit.track (checkbox ("Independent hold times", s.independentHolds, "One hold time per measurement instead of one for all"))
        && s.independentHolds) // start from the master time
        s.holdPeakSeconds = s.holdRmsSeconds = s.holdLoudnessSeconds = s.holdSeconds;

    if (s.independentHolds)
    {
        if (ImGui::CollapsingHeader ("Peak hold", ImGuiTreeNodeFlags_DefaultOpen))
            edit.track (holdChoice (form, "Hold time##peak", s.holdPeakSeconds));
        if (ImGui::CollapsingHeader ("RMS hold", ImGuiTreeNodeFlags_DefaultOpen))
            edit.track (holdChoice (form, "Hold time##rms", s.holdRmsSeconds));
        if (ImGui::CollapsingHeader ("Loudness hold", ImGuiTreeNodeFlags_DefaultOpen))
            edit.track (holdChoice (form, "Hold time##loudness", s.holdLoudnessSeconds));
    }
}

void MeterSettingsDialog::drawMeasurementTab (Edit& edit, SettingsForm& form, const MeterSection& meters)
{
    auto& s = edit.value;
    const MeterSettings defaults;
    ImGui::SeparatorText ("RMS");

    static constexpr const char* kModes[] = { "Sliding window", "Exponential" };
    edit.track (enumChoice (form, "Mode", s.rmsMode, kModes, 2));
    itemTooltip ("Sliding window: the true RMS of the last window length of audio.\n"
                 "Exponential: a smoothed (one-pole) RMS; the window length is the\n"
                 "time constant. Uses no history, decays smoothly, but older audio\n"
                 "never fully drops out and transients read lower.");

    edit.track (form.slider ("Window", s.rmsWindowMs, LevelMeter::kMinWindowMs, LevelMeter::kMaxWindowMs, "%.1f ms", ImGuiSliderFlags_Logarithmic));
    edit.track (valueContextMenu ("##rmsWindowMenu", s.rmsWindowMs, LevelMeter::kMinWindowMs, LevelMeter::kMaxWindowMs, defaults.rmsWindowMs, "%.1f"));
    itemTooltip ("RMS integration time");

    if (s.rmsMode == dsp::RmsMode::SlidingWindow)
    {
        static constexpr const char* kHistories[] = { "Exact", "1 ms blocks" };
        edit.track (enumChoice (form, "History", s.rmsHistory, kHistories, 2));
        itemTooltip ("Exact: keeps every sample of the window (sample-accurate window).\n"
                     "1 ms blocks: keeps 1 ms sums; the window is a whole number of\n"
                     "milliseconds and moves in 1 ms steps. Much less memory, same\n"
                     "result for steady signals.");

        const bool exactMissing = s.rmsHistory == dsp::RmsHistory::Exact
            && (! meters.getEngine (MeterSection::input).getLevel().isExactHistoryAvailable()
                || ! meters.getEngine (MeterSection::output).getLevel().isExactHistoryAvailable());
        if (exactMissing)
            ImGui::TextDisabled ("Too many channels at this sample rate for an exact\n"
                                 "history: using 1 ms blocks.");
    }

    ImGui::SeparatorText ("True Peak and Loudness");
    if (ImGui::BeginTable ("##perMeter", 3, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex (1); ImGui::TextUnformatted ("Input");
        ImGui::TableSetColumnIndex (2); ImGui::TextUnformatted ("Output");

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex (0); ImGui::TextUnformatted ("True peak");
        itemTooltip ("4x oversampled peak (ITU-R BS.1770), in dBTP.\n"
                     "Replaces the sample peak in the bars and readouts.");
        ImGui::TableSetColumnIndex (1); edit.track (checkbox ("##tpIn", s.truePeakInput));
        ImGui::TableSetColumnIndex (2); edit.track (checkbox ("##tpOut", s.truePeakOutput));

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex (0); ImGui::TextUnformatted ("Loudness (LUFS)");
        itemTooltip ("Momentary, short-term and integrated loudness and loudness range\n"
                     "(ITU-R BS.1770 / EBU R128).");
        ImGui::TableSetColumnIndex (1); edit.track (checkbox ("##lufsIn", s.loudnessInput));
        ImGui::TableSetColumnIndex (2); edit.track (checkbox ("##lufsOut", s.loudnessOutput));
        ImGui::EndTable();
    }

    edit.track (checkbox ("Mono as dual mono", s.monoAsDualMono,
                          "Measures a mono signal as if it were played on two speakers\n"
                          "(+3 dB, EBU Tech 3341 / 3343). Off: BS.1770 as written\n"
                          "(one channel, weight 1)."));
}

MeterAction MeterSettingsDialog::drawPlaybackTab (Edit& edit)
{
    auto& s = edit.value;
    ImGui::SeparatorText ("When playback starts");
    edit.track (checkbox ("Reset holds", s.resetHoldsOnPlayback,
                          "Clears holds and peak/RMS maxima each time the host starts playing"));
    edit.track (checkbox ("Reset loudness", s.resetLoudnessOnPlayback,
                          "Starts a new integrated loudness / LRA measurement each time\n"
                          "the host starts playing. Off: integrate until reset by hand."));
    ImGui::Spacing();
    return ImGui::Button ("Reset Loudness Now") ? MeterAction::ResetLoudness : MeterAction::None;
}

void MeterSettingsDialog::drawReadoutsTab (Edit& edit, SettingsForm& form)
{
    auto& s = edit.value;
    ImGui::SeparatorText ("Level");
    edit.track (checkbox ("Peak", s.showPeakReadout, "Highest peak since the last reset (dBTP when true peak is on)"));
    edit.track (checkbox ("RMS", s.showRmsReadout, "Highest RMS since the last reset"));
    edit.track (checkbox ("Per-channel values", s.perChannelReadouts,
                          "Current peak and RMS under each channel bar,\nwhen the bars are wide enough for the text"));

    ImGui::SeparatorText ("Loudness");
    edit.track (checkbox ("Momentary (M)", s.showMomentary, "400 ms loudness"));
    edit.track (checkbox ("Short-term (S)", s.showShortTerm, "3 s loudness"));
    edit.track (checkbox ("Integrated (I)", s.showIntegrated, "Gated loudness since the last loudness reset"));
    edit.track (checkbox ("Loudness range (LRA)", s.showRange,
                          "Spread of short-term loudness since the last loudness reset\n(EBU Tech 3342), in LU"));
    edit.track (checkbox ("Show maximum", s.showLoudnessMax,
                          "Adds the highest momentary / short-term value since the last\nloudness reset, in brackets"));

    static constexpr const char* kBars[] = { "Off", "Momentary", "Short-term", "Integrated" };
    edit.track (enumChoice (form, "Loudness bar", s.loudnessBar, kBars, 4));
    itemTooltip ("Extra bar next to the channels, on the same dB scale\n"
                 "(LUFS values read as dB): momentary (M), short-term (S)\n"
                 "or integrated (I) loudness. Labelled with the letter\n"
                 "when channel labels are on.");

    ImGui::SeparatorText ("Channels");
    edit.track (checkbox ("Channel labels", s.showChannelLabels,
                          "Channel names under the bars (L, R, C, Lfe, Ls, ...),\nwhen they fit"));
}

void MeterSettingsDialog::drawScaleTab (Edit& edit, SettingsForm& form)
{
    auto& s = edit.value;
    const MeterSettings defaults;

    // Min/max can't cross: each slider is bounded by the other.
    const float minLimit = s.range.maxDb - MeterRange::kMinSpanDb;
    edit.track (form.slider ("Minimum", s.range.minDb, MeterRange::kLowestMinDb, minLimit, "%.1f dB"));
    edit.track (valueContextMenu ("##minMenu", s.range.minDb, MeterRange::kLowestMinDb, minLimit, std::min (defaults.range.minDb, minLimit), "%.1f"));
    itemTooltip ("Bottom of the meter scale");

    const float maxLimit = s.range.minDb + MeterRange::kMinSpanDb;
    edit.track (form.slider ("Maximum", s.range.maxDb, maxLimit, MeterRange::kHighestMaxDb, "%.1f dB"));
    edit.track (valueContextMenu ("##maxMenu", s.range.maxDb, maxLimit, MeterRange::kHighestMaxDb, std::max (defaults.range.maxDb, maxLimit), "%.1f"));
    itemTooltip ("Top of the meter scale");

    edit.track (form.slider ("Skew", s.range.skew, MeterRange::kMinSkew, MeterRange::kMaxSkew, "%.2f", ImGuiSliderFlags_Logarithmic));
    edit.track (valueContextMenu ("##skewMenu", s.range.skew, MeterRange::kMinSkew, MeterRange::kMaxSkew, defaults.range.skew, "%.2f"));
    itemTooltip ("Scale non-linearity. 1 = linear in dB;\nabove 1 gives more room to loud levels, below 1 to quiet ones.");

    int tickStep = static_cast<int> (s.tickStepDb);
    if (edit.track (form.sliderInt ("Tick Step", tickStep, 1, 12, "%d dB")))
        s.tickStepDb = static_cast<float> (tickStep);
    edit.track (valueContextMenu ("##tickMenu", s.tickStepDb, 1.0f, 12.0f, defaults.tickStepDb, "%.0f"));
    itemTooltip ("Interval of the scale ticks and labels.\n"
                 "Where the scale is compressed, labels that would overlap\nare left out; their ticks remain.");
    s.tickStepDb = std::round (s.tickStepDb);

    edit.track (checkbox ("Show Scale Values", s.showTickLabels, "Shows the dB values next to the scale"));

    edit.track (form.slider ("Value size", s.scaleTextPercent, MeterSettings::kMinScaleTextPercent, MeterSettings::kMaxScaleTextPercent, "%.0f %%"));
    edit.track (valueContextMenu ("##valueSizeMenu", s.scaleTextPercent, MeterSettings::kMinScaleTextPercent,
                                  MeterSettings::kMaxScaleTextPercent, defaults.scaleTextPercent, "%.0f"));
    itemTooltip ("Size of the dB values on the scale (and of the channel labels).\n"
                 "Larger values make the scale take more width.");
}
} // namespace asx::meter
