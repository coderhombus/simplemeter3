#pragma once

#include "../dsp/LevelMeter.h"
#include "../dsp/MeterScale.h"

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sm3::state
{

/**
    Non-automatable plugin state: meter measurement and display settings plus editor
    preferences. Saved with the session/preset (see PluginProcessor::getStateInformation).

    Plain C++ so validation and (de)serialisation are unit tested without JUCE: the
    processor maps the key/value pairs onto XML attributes.

    To add a setting: add the field, clamp it in sanitised(), and add one line to each of
    toKeyValues() and fromKeyValues(). Missing keys keep their defaults, so older states load.
*/
struct MeterSettings
{
    /** Bump when the meaning of an existing key changes (adding keys does not need a bump). */
    static constexpr int kVersion = 1;

    static constexpr int kMinEditorWidth  = 400;
    static constexpr int kMinEditorHeight = 300;
    static constexpr int kMaxEditorSize   = 4096;

    // Measurement
    float rmsWindowMs = dsp::LevelMeter::kDefaultWindowMs;
    dsp::RmsMode rmsMode = dsp::RmsMode::SlidingWindow;

    // Display
    dsp::MeterRange range {};
    float tickStepDb = 6.0f;
    bool showTickLabels = true;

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
        s.tickStepDb = std::isfinite (s.tickStepDb) ? std::clamp (std::round (s.tickStepDb), 1.0f, 12.0f) : 6.0f;
        s.editorWidth  = std::clamp (s.editorWidth,  kMinEditorWidth,  kMaxEditorSize);
        s.editorHeight = std::clamp (s.editorHeight, kMinEditorHeight, kMaxEditorSize);
        return s;
    }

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
            { "autoHideTabBar",     autoHideTabBar ? 1.0 : 0.0 },
            { "allowKeyboardInput", allowKeyboardInput ? 1.0 : 0.0 },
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
        readBool  ("autoHideTabBar", s.autoHideTabBar);
        readBool  ("allowKeyboardInput", s.allowKeyboardInput);
        readInt   ("editorWidth", s.editorWidth);
        readInt   ("editorHeight", s.editorHeight);

        return s.sanitised();
    }

    bool operator== (const MeterSettings&) const = default;
};

} // namespace sm3::state
