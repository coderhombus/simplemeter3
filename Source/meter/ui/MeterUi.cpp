#include "MeterUi.h"

#include "framework/ui/Scoped.h"
#include "framework/ui/Widgets.h"
#include "meter/MeterSection.h"
#include "third_party/imgui/imgui.h"

namespace asx::meter
{
MeterUi::MeterUi (MeterSection& metersToUse) : meters (metersToUse)
{
    // Drop peaks that accumulated while no editor was open, so they don't show as one burst.
    for (int i = 0; i < MeterSection::count; ++i)
    {
        auto& engine = meters.getEngine (i);
        for (int ch = 0; ch < kMaxChannels; ++ch)
        {
            engine.getLevel().takePeak (ch);
            engine.takeTruePeak (ch);
        }
        engine.takeMomentaryPeak();
        engine.takeShortTermPeak();
    }
}

void MeterUi::syncLayout()
{
    // The channel layout (names) changes only in prepareToPlay; copy it when it does.
    if (const auto generation = meters.getLayoutGeneration(); generation != seenLayoutGeneration)
    {
        seenLayoutGeneration = generation;
        const auto layout = meters.getLayoutInfo();
        for (auto& view : views)
            view.setLayout (layout);
    }
}

void MeterUi::drawMeter (int index, const ImVec2& size, const MeterSettings& settings)
{
    syncLayout();

    auto action = MeterAction::None;
    {
        const fw::ui::Child child (index == MeterSection::input ? "##inputMeter" : "##outputMeter", size, ImGuiChildFlags_Borders,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoResize);
        if (child)
            action = views[static_cast<size_t> (index)].draw (meters.getEngine (index), meters.getHoldState (index),
                                                              settings, ImGui::GetIO().DeltaTime);
    }
    apply (action);
}

void MeterUi::drawDialogs (fw::ui::SettingsEdit<MeterSettings>& edit)
{
    apply (dialog.draw (edit, meters));
}

void MeterUi::drawMenuItems()
{
    using fw::ui::itemTooltip;

    // "..." = opens a dialog (drawn by drawDialogs()).
    if (ImGui::MenuItem ("Meters..."))
        dialog.open();
    itemTooltip ("Measurement, readout, hold and scale settings\nfor both meters", ImGuiHoveredFlags_DelayNormal);

    ImGui::Separator();

    if (ImGui::MenuItem ("Reset Holds"))
        apply (MeterAction::ResetHolds);
    itemTooltip ("Clears the hold indicators and the peak/RMS maxima\n(same as clicking a meter)", ImGuiHoveredFlags_DelayNormal);

    if (ImGui::MenuItem ("Reset Loudness", nullptr, false, meters.isLoudnessActive()))
        apply (MeterAction::ResetLoudness);
    itemTooltip ("Starts a new loudness measurement: clears integrated loudness,\nloudness range and the momentary/short-term maxima",
                 ImGuiHoveredFlags_DelayNormal);
}

std::span<const fw::ui::ShortcutRow> MeterUi::shortcutRows() noexcept
{
    static constexpr fw::ui::ShortcutRow rows[] = {
        { "Click meter", "Reset holds and peak/RMS maxima" },
        { "Right-click meter", "Reset holds / reset loudness" },
    };
    return rows;
}

void MeterUi::apply (MeterAction action)
{
    switch (action)
    {
        case MeterAction::ResetHolds:    resetHolds(); break;
        case MeterAction::ResetLoudness: meters.requestLoudnessReset(); break;
        case MeterAction::None:          break;
    }
}

void MeterUi::resetHolds()
{
    for (int i = 0; i < MeterSection::count; ++i)
        views[static_cast<size_t> (i)].resetHolds (meters.getHoldState (i));
}
} // namespace asx::meter
