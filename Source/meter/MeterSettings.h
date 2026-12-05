#pragma once

#include "meter/dsp/LevelMeter.h"
#include "meter/dsp/MeterScale.h"

#include <cmath>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace asx::meter
{

/**
    Non-automatable plugin state: meter measurement and display settings plus editor
    preferences. Saved with the session/preset (see PluginProcessor::getStateInformation).

    Plain C++ so validation and (de)serialisation are unit tested without JUCE: the
    processor maps the key/value pairs onto XML attributes.

    To add a setting: add the field, clamp it in sanitised(), and add one line to each of
    toKeyValues() and fromKeyValues(). Missing keys keep their defaults, so older states load.
*/
/** Bar shown next to the channel bars for loudness. */
enum class LoudnessBar : int { Off = 0, Momentary = 1, ShortTerm = 2, Integrated = 3 };

/** Tabs of the Meter Settings dialog; each can be reset to its defaults on its own. */
enum class SettingsGroup : int { Measurement, Readouts, Holds, Playback, Scale, Display };

struct MeterSettings
{
    /** Bump when the meaning of an existing key changes (adding keys does not need a bump). */
    static constexpr int kVersion = 1;

    static constexpr int kMinEditorWidth  = 400;
    static constexpr int kMinEditorHeight = 300;
    static constexpr int kMaxEditorSize   = 4096;

    static constexpr float kHoldInfinite = -1.0f;
    /** Hold times offered in the UI (seconds; kHoldInfinite = until reset). */
    static constexpr float kHoldChoices[] = { 0.5f, 1.0f, 2.0f, 3.0f, 5.0f, 10.0f, kHoldInfinite };
    /** GUI frame-rate cap: 0 = display rate. */
    static constexpr int kFrameRateChoices[] = { 0, 30, 60, 120 };

    // Measurement
    float rmsWindowMs = dsp::LevelMeter::kDefaultWindowMs;
    dsp::RmsMode rmsMode = dsp::RmsMode::SlidingWindow;
    dsp::RmsHistory rmsHistory = dsp::RmsHistory::Exact;
    bool truePeakInput = false, truePeakOutput = true;  // replaces sample peak on that meter
    bool loudnessInput = false, loudnessOutput = true;
    bool monoAsDualMono = false;

    // Readouts
    bool showPeakReadout = true, showRmsReadout = true;
    bool showMomentary = true, showShortTerm = true, showIntegrated = true, showRange = false;
    bool showLoudnessMax = false;   // max momentary / short-term next to the current values
    bool perChannelReadouts = true;
    bool showChannelLabels = false;
    LoudnessBar loudnessBar = LoudnessBar::Off;

    // Hold indicators (one master time unless independentHolds)
    float holdSeconds = 2.0f;
    bool independentHolds = false;
    bool holdPeak = true, holdRms = false, holdLoudness = true;
    float holdPeakSeconds = 2.0f, holdRmsSeconds = 2.0f, holdLoudnessSeconds = 2.0f;

    // Playback
    bool resetHoldsOnPlayback = false;
    bool resetLoudnessOnPlayback = false;

    // Display
    int frameRateCap = 0;

    // Scale
    dsp::MeterRange range {};
    float tickStepDb = 6.0f;
    bool showTickLabels = true;
    float scaleTextPercent = 100.0f; // size of the scale's dB values (font and axis width)
    static constexpr float kMinScaleTextPercent = 60.0f, kMaxScaleTextPercent = 160.0f;

    // Editor
    bool autoHideTabBar = true; ///< "Show Tab Bar" menu item (true: auto-hide, false: no tab bar)
    bool allowKeyboardInput = true;
    int editorWidth = 768;
    int editorHeight = 512;

    MeterSettings sanitised() const noexcept
    {
        MeterSettings s = *this;
        s.rmsWindowMs = dsp::LevelMeter::clampWindowMs (s.rmsWindowMs);
        if (s.rmsMode != dsp::RmsMode::SlidingWindow && s.rmsMode != dsp::RmsMode::Exponential)
            s.rmsMode = dsp::RmsMode::SlidingWindow;
        s.range = s.range.sanitised();
        s.scaleTextPercent = std::isfinite (s.scaleTextPercent)
            ? std::clamp (s.scaleTextPercent, kMinScaleTextPercent, kMaxScaleTextPercent) : 100.0f;
        s.tickStepDb = std::isfinite (s.tickStepDb) ? std::clamp (std::round (s.tickStepDb), 1.0f, 12.0f) : 6.0f;
        if (s.rmsHistory != dsp::RmsHistory::Exact && s.rmsHistory != dsp::RmsHistory::Millisecond)
            s.rmsHistory = dsp::RmsHistory::Exact;
        if (s.loudnessBar != LoudnessBar::Off && s.loudnessBar != LoudnessBar::Momentary && s.loudnessBar != LoudnessBar::ShortTerm
            && s.loudnessBar != LoudnessBar::Integrated)
            s.loudnessBar = LoudnessBar::Off;
        s.holdSeconds = nearestHold (s.holdSeconds);
        s.holdPeakSeconds = nearestHold (s.holdPeakSeconds);
        s.holdRmsSeconds = nearestHold (s.holdRmsSeconds);
        s.holdLoudnessSeconds = nearestHold (s.holdLoudnessSeconds);
        if (std::find (std::begin (kFrameRateChoices), std::end (kFrameRateChoices), s.frameRateCap) == std::end (kFrameRateChoices))
            s.frameRateCap = 0;
        s.editorWidth  = std::clamp (s.editorWidth,  kMinEditorWidth,  kMaxEditorSize);
        s.editorHeight = std::clamp (s.editorHeight, kMinEditorHeight, kMaxEditorSize);
        return s;
    }

    /** Resets the settings of one dialog tab to their defaults; everything else is kept. */
    void resetGroup (SettingsGroup group) noexcept
    {
        const MeterSettings d;
        switch (group)
        {
            case SettingsGroup::Measurement:
                rmsWindowMs = d.rmsWindowMs; rmsMode = d.rmsMode; rmsHistory = d.rmsHistory;
                truePeakInput = d.truePeakInput; truePeakOutput = d.truePeakOutput;
                loudnessInput = d.loudnessInput; loudnessOutput = d.loudnessOutput;
                monoAsDualMono = d.monoAsDualMono;
                break;
            case SettingsGroup::Readouts:
                showPeakReadout = d.showPeakReadout; showRmsReadout = d.showRmsReadout;
                showMomentary = d.showMomentary; showShortTerm = d.showShortTerm;
                showIntegrated = d.showIntegrated; showRange = d.showRange;
                showLoudnessMax = d.showLoudnessMax; perChannelReadouts = d.perChannelReadouts;
                showChannelLabels = d.showChannelLabels; loudnessBar = d.loudnessBar;
                break;
            case SettingsGroup::Holds:
                holdSeconds = d.holdSeconds; independentHolds = d.independentHolds;
                holdPeak = d.holdPeak; holdRms = d.holdRms; holdLoudness = d.holdLoudness;
                holdPeakSeconds = d.holdPeakSeconds; holdRmsSeconds = d.holdRmsSeconds;
                holdLoudnessSeconds = d.holdLoudnessSeconds;
                break;
            case SettingsGroup::Playback:
                resetHoldsOnPlayback = d.resetHoldsOnPlayback;
                resetLoudnessOnPlayback = d.resetLoudnessOnPlayback;
                break;
            case SettingsGroup::Scale:
                range = d.range; tickStepDb = d.tickStepDb; showTickLabels = d.showTickLabels;
                scaleTextPercent = d.scaleTextPercent;
                break;
            case SettingsGroup::Display:
                frameRateCap = d.frameRateCap;
                break;
        }
    }

    /** Every meter setting (all dialog tabs); editor preferences (menu items, size) are kept. */
    void resetMeterSettings() noexcept
    {
        for (auto g : { SettingsGroup::Measurement, SettingsGroup::Readouts, SettingsGroup::Holds,
                        SettingsGroup::Playback, SettingsGroup::Scale, SettingsGroup::Display })
            resetGroup (g);
    }

    /** Snaps to the closest offered hold time (anything negative = infinite). */
    static float nearestHold (float seconds) noexcept
    {
        if (! std::isfinite (seconds))
            return 2.0f;
        if (seconds < 0.0f)
            return kHoldInfinite;
        float best = kHoldChoices[0];
        for (float c : kHoldChoices)
            if (c > 0.0f && std::abs (c - seconds) < std::abs (best - seconds))
                best = c;
        return best;
    }

    /** Hold time in seconds for each measurement (kHoldInfinite = until reset; 0 = no hold). */
    float peakHold() const noexcept     { return holdPeak ? (independentHolds ? holdPeakSeconds : holdSeconds) : 0.0f; }
    float rmsHold() const noexcept      { return holdRms ? (independentHolds ? holdRmsSeconds : holdSeconds) : 0.0f; }
    float loudnessHold() const noexcept { return holdLoudness ? (independentHolds ? holdLoudnessSeconds : holdSeconds) : 0.0f; }

    std::vector<std::pair<std::string, double>> toKeyValues() const
    {
        return {
            { "rmsWindowMs",        rmsWindowMs },
            { "rmsMode",            static_cast<double> (static_cast<int> (rmsMode)) },
            { "meterMinDb",         range.minDb },
            { "meterMaxDb",         range.maxDb },
            { "skew",               range.skew },
            { "tickStepDb",         tickStepDb },
            { "showTickLabels",     showTickLabels ? 1.0 : 0.0 },
            { "scaleTextPercent",   scaleTextPercent },
            { "autoHideTabBar",     autoHideTabBar ? 1.0 : 0.0 },
            { "allowKeyboardInput", allowKeyboardInput ? 1.0 : 0.0 },
            { "rmsHistory",         static_cast<double> (static_cast<int> (rmsHistory)) },
            { "truePeakInput",      truePeakInput ? 1.0 : 0.0 },
            { "truePeakOutput",     truePeakOutput ? 1.0 : 0.0 },
            { "loudnessInput",      loudnessInput ? 1.0 : 0.0 },
            { "loudnessOutput",     loudnessOutput ? 1.0 : 0.0 },
            { "monoAsDualMono",     monoAsDualMono ? 1.0 : 0.0 },
            { "showPeakReadout",    showPeakReadout ? 1.0 : 0.0 },
            { "showRmsReadout",     showRmsReadout ? 1.0 : 0.0 },
            { "showMomentary",      showMomentary ? 1.0 : 0.0 },
            { "showShortTerm",      showShortTerm ? 1.0 : 0.0 },
            { "showIntegrated",     showIntegrated ? 1.0 : 0.0 },
            { "showRange",          showRange ? 1.0 : 0.0 },
            { "showLoudnessMax",    showLoudnessMax ? 1.0 : 0.0 },
            { "perChannelReadouts", perChannelReadouts ? 1.0 : 0.0 },
            { "showChannelLabels",  showChannelLabels ? 1.0 : 0.0 },
            { "loudnessBar",        static_cast<double> (static_cast<int> (loudnessBar)) },
            { "holdSeconds",        holdSeconds },
            { "independentHolds",   independentHolds ? 1.0 : 0.0 },
            { "holdPeak",           holdPeak ? 1.0 : 0.0 },
            { "holdRms",            holdRms ? 1.0 : 0.0 },
            { "holdLoudness",       holdLoudness ? 1.0 : 0.0 },
            { "holdPeakSeconds",    holdPeakSeconds },
            { "holdRmsSeconds",     holdRmsSeconds },
            { "holdLoudnessSeconds", holdLoudnessSeconds },
            { "resetHoldsOnPlayback", resetHoldsOnPlayback ? 1.0 : 0.0 },
            { "resetLoudnessOnPlayback", resetLoudnessOnPlayback ? 1.0 : 0.0 },
            { "frameRateCap",       static_cast<double> (frameRateCap) },
            { "editorWidth",        editorWidth },
            { "editorHeight",       editorHeight },
        };
    }

    /** Builds settings from a lookup; missing or non-finite values keep their defaults.
        The result is always sanitised. */
    static MeterSettings fromKeyValues (const std::function<std::optional<double> (std::string_view)>& lookup)
    {
        MeterSettings s;

        auto get = [&lookup] (std::string_view key) -> std::optional<double>
        {
            if (auto v = lookup (key); v && std::isfinite (*v))
                return v;
            return std::nullopt;
        };
        auto readFloat = [&] (std::string_view key, float& out) { if (auto v = get (key)) out = static_cast<float> (*v); };
        auto readBool  = [&] (std::string_view key, bool& out)  { if (auto v = get (key)) out = (*v != 0.0); };
        auto readInt   = [&] (std::string_view key, int& out)
        {
            if (auto v = get (key); v && std::abs (*v) < 1.0e6)
                out = static_cast<int> (std::lround (*v));
        };

        readFloat ("rmsWindowMs", s.rmsWindowMs);
        if (auto v = get ("rmsMode"))
            s.rmsMode = (std::lround (*v) == static_cast<long> (dsp::RmsMode::Exponential)) ? dsp::RmsMode::Exponential
                                                                                            : dsp::RmsMode::SlidingWindow;
        readFloat ("meterMinDb", s.range.minDb);
        readFloat ("meterMaxDb", s.range.maxDb);
        readFloat ("skew", s.range.skew);
        readFloat ("tickStepDb", s.tickStepDb);
        readBool  ("showTickLabels", s.showTickLabels);
        readFloat ("scaleTextPercent", s.scaleTextPercent);
        readBool  ("autoHideTabBar", s.autoHideTabBar);
        readBool  ("allowKeyboardInput", s.allowKeyboardInput);
        if (auto v = get ("rmsHistory"))
            s.rmsHistory = std::lround (*v) == static_cast<long> (dsp::RmsHistory::Millisecond) ? dsp::RmsHistory::Millisecond
                                                                                               : dsp::RmsHistory::Exact;
        readBool  ("truePeakInput", s.truePeakInput);
        readBool  ("truePeakOutput", s.truePeakOutput);
        readBool  ("loudnessInput", s.loudnessInput);
        readBool  ("loudnessOutput", s.loudnessOutput);
        readBool  ("monoAsDualMono", s.monoAsDualMono);
        readBool  ("showPeakReadout", s.showPeakReadout);
        readBool  ("showRmsReadout", s.showRmsReadout);
        readBool  ("showMomentary", s.showMomentary);
        readBool  ("showShortTerm", s.showShortTerm);
        readBool  ("showIntegrated", s.showIntegrated);
        readBool  ("showRange", s.showRange);
        readBool  ("showLoudnessMax", s.showLoudnessMax);
        readBool  ("perChannelReadouts", s.perChannelReadouts);
        readBool  ("showChannelLabels", s.showChannelLabels);
        if (auto v = get ("loudnessBar"))
        {
            const long bar = std::lround (*v);
            s.loudnessBar = (bar >= 0 && bar <= 3) ? static_cast<LoudnessBar> (bar) : LoudnessBar::Off;
        }
        readFloat ("holdSeconds", s.holdSeconds);
        readBool  ("independentHolds", s.independentHolds);
        readBool  ("holdPeak", s.holdPeak);
        readBool  ("holdRms", s.holdRms);
        readBool  ("holdLoudness", s.holdLoudness);
        readFloat ("holdPeakSeconds", s.holdPeakSeconds);
        readFloat ("holdRmsSeconds", s.holdRmsSeconds);
        readFloat ("holdLoudnessSeconds", s.holdLoudnessSeconds);
        readBool  ("resetHoldsOnPlayback", s.resetHoldsOnPlayback);
        readBool  ("resetLoudnessOnPlayback", s.resetLoudnessOnPlayback);
        readInt   ("frameRateCap", s.frameRateCap);
        readInt   ("editorWidth", s.editorWidth);
        readInt   ("editorHeight", s.editorHeight);

        return s.sanitised();
    }

    bool operator== (const MeterSettings&) const = default;
};

} // namespace asx::meter
