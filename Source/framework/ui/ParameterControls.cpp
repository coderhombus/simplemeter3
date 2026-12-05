#include "ParameterControls.h"

#include "framework/imgui/ImGuiJuceInput.h"
#include "framework/params/ParameterGestureQueue.h"
#include "framework/ui/Scoped.h"
#include "framework/ui/Widgets.h"
#include "third_party/imgui-knobs/imgui-knobs.h"
#include "third_party/imgui/imgui.h"

#include <cmath>
#include <cstring>

namespace asx::fw::ui
{
namespace
{
/** Frames a sent value keeps being shown while the message thread applies it. */
constexpr int kPendingFrames = 30;

float snapNormalised (const juce::RangedAudioParameter& p, float normalised)
{
    const auto& range = p.getNormalisableRange();
    return range.convertTo0to1 (range.snapToLegalValue (range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, normalised))));
}
} // namespace

ParameterControls::ParameterControls (juce::AudioProcessor& processor, params::ParameterGestureQueue& gesturesToUse)
    : gestures (gesturesToUse)
{
    for (auto* p : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr)
            continue;

        Control c;
        c.parameter = ranged;
        c.name = ranged->getName (64).toStdString();
        c.knobLabel = c.name + "##" + ranged->paramID.toStdString();
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (ranged))
            for (const auto& label : choice->choices)
                c.choiceLabels.push_back (label.toStdString());
        controls.push_back (std::move (c));
    }
    for (auto& c : controls) // pointers only once the strings no longer move
        for (const auto& label : c.choiceLabels)
            c.choicePointers.push_back (label.c_str());
}

ParameterControls::Control* ParameterControls::find (const char* parameterId)
{
    for (auto& c : controls)
        if (c.parameter->paramID == parameterId)
            return &c;
    jassertfalse; // no such parameter
    return nullptr;
}

const char* ParameterControls::name (const char* parameterId)
{
    auto* c = find (parameterId);
    return c != nullptr ? c->name.c_str() : "";
}

float ParameterControls::currentValue (Control& c)
{
    const float actual = c.parameter->getValue();
    if (c.pendingFrames > 0)
    {
        if (c.active || std::abs (actual - c.editValue) > 1.0e-6f)
        {
            if (! c.active)
                --c.pendingFrames;
            return c.editValue;
        }
        c.pendingFrames = 0;
    }
    return actual;
}

void ParameterControls::refreshText (Control& c, float normalised)
{
    if (normalised == c.shownValue)
        return;
    c.shownValue = normalised;
    c.parameter->getText (normalised, 0).copyToUTF8 (c.text, sizeof (c.text)); // allocates only on change

    // ImGui uses the text as a format string: escape '%'.
    std::size_t out = 0;
    for (const char* in = c.text; *in != 0 && out + 2 < sizeof (c.format); ++in)
    {
        if (*in == '%')
            c.format[out++] = '%';
        c.format[out++] = *in;
    }
    c.format[out] = 0;
}

void ParameterControls::send (Control& c, float normalised)
{
    c.editValue = normalised;
    c.pendingFrames = kPendingFrames;
    gestures.set (*c.parameter, normalised);
}

void ParameterControls::sendOnce (Control& c, float normalised)
{
    normalised = snapNormalised (*c.parameter, normalised);
    if (c.active)
    {
        send (c, normalised);
        return;
    }
    gestures.begin (*c.parameter);
    send (c, normalised);
    gestures.end (*c.parameter);
}

bool ParameterControls::finishItem (Control& c, bool dragged, bool changed, float newValue)
{
    c.lastDrawnFrame = ImGui::GetFrameCount();

    // Drag controls: the gesture spans the time the item is held. (Click controls send
    // begin/set/end at once, in sendOnce().)
    if (dragged)
    {
        const bool activeNow = ImGui::IsItemActive();
        if (activeNow && ! c.active)
            gestures.begin (*c.parameter);
        if (changed)
            send (c, snapNormalised (*c.parameter, newValue));
        if (! activeNow && c.active)
            gestures.end (*c.parameter);
        c.active = activeNow;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const ScopedId id (c.parameter);

    // Double-click: default value.
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (ImGuiMouseButton_Left))
    {
        sendOnce (c, c.parameter->getDefaultValue());
        changed = true;
    }

    // Ctrl/Cmd+click: type a value.
    if (ImGui::IsItemClicked (ImGuiMouseButton_Left) && (io.KeyCtrl || io.KeySuper))
    {
        std::strncpy (c.typed, c.text, sizeof (c.typed) - 1);
        ImGui::OpenPopup ("##type");
    }
    if (ImGui::BeginPopup ("##type"))
    {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        if (ImGui::InputText ("##text", c.typed, sizeof (c.typed), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
        {
            sendOnce (c, c.parameter->getValueForText (juce::String::fromUTF8 (c.typed)));
            changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Right-click: Copy / Paste / Reset to Default.
    if (ImGui::IsItemClicked (ImGuiMouseButton_Right))
    {
        ImGuiJuceInput::requestClipboardRefreshForCurrentContext();
        ImGui::OpenPopup ("##menu");
    }
    if (ImGui::BeginPopup ("##menu"))
    {
        if (ImGui::MenuItem ("Copy"))
            ImGui::SetClipboardText (c.text);
        const char* clip = ImGui::GetClipboardText();
        if (ImGui::MenuItem ("Paste", nullptr, false, clip != nullptr && *clip != 0))
        {
            sendOnce (c, c.parameter->getValueForText (juce::String::fromUTF8 (clip)));
            changed = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem ("Reset to Default"))
        {
            sendOnce (c, c.parameter->getDefaultValue());
            changed = true;
        }
        ImGui::EndPopup();
    }
    return changed;
}

//==============================================================================
bool ParameterControls::slider (const char* parameterId, float width)
{
    auto* c = find (parameterId);
    if (c == nullptr)
        return false;

    float value = currentValue (*c);
    refreshText (*c, value);
    const ScopedId id (c->parameter);
    if (width > 0.0f)
        ImGui::SetNextItemWidth (width);
    const bool changed = ImGui::SliderFloat ("##slider", &value, 0.0f, 1.0f, c->format,
                                             ImGuiSliderFlags_NoInput | ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);
    return finishItem (*c, true, changed, value);
}

bool ParameterControls::knob (const char* parameterId, float size)
{
    auto* c = find (parameterId);
    if (c == nullptr)
        return false;

    float value = currentValue (*c);
    refreshText (*c, value);
    const float width = size > 0.0f ? size : ImGui::GetTextLineHeight() * 4.0f;
    const float left = ImGui::GetCursorPosX();
    const bool changed = ImGuiKnobs::Knob (c->knobLabel.c_str(), &value, 0.0f, 1.0f, 0.0f, c->format, ImGuiKnobVariant_WiperDot, width,
                                           ImGuiKnobFlags_NoInput | ImGuiKnobFlags_AlwaysClamp | ImGuiKnobFlags_NoTitle);
    const bool result = finishItem (*c, true, changed, value);

    // The value, centred under the knob (after finishItem: it must see the knob as the last item).
    refreshText (*c, currentValue (*c));
    ImGui::SetCursorPosX (left + (width - ImGui::CalcTextSize (c->text).x) * 0.5f);
    ImGui::TextUnformatted (c->text);
    return result;
}

bool ParameterControls::toggle (const char* parameterId)
{
    auto* c = find (parameterId);
    if (c == nullptr)
        return false;

    bool on = currentValue (*c) >= 0.5f;
    const ScopedId id (c->parameter);
    const bool clicked = ImGui::Checkbox (c->name.c_str(), &on);
    if (clicked)
        sendOnce (*c, on ? 1.0f : 0.0f);
    refreshText (*c, on ? 1.0f : 0.0f);
    return finishItem (*c, false, false, 0.0f) || clicked;
}

bool ParameterControls::choice (const char* parameterId)
{
    auto* c = find (parameterId);
    if (c == nullptr || c->choicePointers.empty())
        return false;

    const auto& range = c->parameter->getNormalisableRange();
    const float value = currentValue (*c);
    int index = static_cast<int> (std::lround (range.convertFrom0to1 (value)));
    refreshText (*c, value);
    const bool clicked = buttonSelector (c->name.c_str(), index, c->choicePointers.data(), static_cast<int> (c->choicePointers.size()));
    if (clicked)
        sendOnce (*c, range.convertTo0to1 (static_cast<float> (index)));
    return finishItem (*c, false, false, 0.0f) || clicked;
}

void ParameterControls::endFrame()
{
    // A control that was being dragged but wasn't drawn this frame (its panel closed) ends its gesture.
    const int frame = ImGui::GetFrameCount();
    for (auto& c : controls)
        if (c.active && c.lastDrawnFrame != frame)
        {
            gestures.end (*c.parameter);
            c.active = false;
        }
}
} // namespace asx::fw::ui
