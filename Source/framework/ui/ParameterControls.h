#pragma once

#include <JuceHeader.h>

#include <string>
#include <vector>

namespace asx::fw::params { class ParameterGestureQueue; }

namespace asx::fw::ui
{
/**
    ImGui controls bound to the plugin's parameters (slider, knob, toggle, choice).

    - Every edit is a host gesture: begin when the control is grabbed, values while it moves,
      end when it is released (a click on a toggle or choice is begin/set/end at once). The
      gestures travel through a ParameterGestureQueue to the message thread.
    - Controls work in the parameter's normalised 0..1 space and show the parameter's own text
      (its Format), so the host, the plugin and typed entry agree.
    - Double-click: default value. Right-click: Copy / Paste / Reset to Default.
      Ctrl+click (Cmd+click on macOS): type a value, parsed by the parameter.
    - No allocation per frame: text is re-made only when a value changes.

    Owned by the editor, created on the message thread (it caches every parameter of the
    processor), used only in the render callback. Call endFrame() once per frame after drawing,
    so a control that disappears mid-drag still ends its gesture.
*/
class ParameterControls
{
public:
    ParameterControls (juce::AudioProcessor& processor, params::ParameterGestureQueue& gestures);

    /** Each returns true when the user changed the value this frame. */
    bool slider (const char* parameterId, float width = 0.0f);
    /** A knob with its value underneath; the caller places it (set the cursor to centre it). */
    bool knob (const char* parameterId, float size = 0.0f);
    bool toggle (const char* parameterId);
    bool choice (const char* parameterId);

    /** The parameter's name (for a label next to a slider). */
    const char* name (const char* parameterId);

    void endFrame();

private:
    struct Control
    {
        juce::RangedAudioParameter* parameter = nullptr;
        std::string name, knobLabel;
        std::vector<std::string> choiceLabels;
        std::vector<const char*> choicePointers;

        float shownValue = -1.0f;   // normalised value the text was made for
        char text[48] {};           // the parameter's text for shownValue
        char format[100] {};        // text with '%' escaped, for ImGui format strings
        char typed[64] {};          // typed-entry buffer

        float editValue = 0.0f;     // last value sent; shown until the parameter catches up
        int pendingFrames = 0;
        bool active = false;        // a gesture is open
        int lastDrawnFrame = -1;
    };

    Control* find (const char* parameterId);
    float currentValue (Control&);
    void refreshText (Control&, float normalised);

    /** After the control's item: gesture edges, double-click reset, context menu, typed entry. */
    bool finishItem (Control&, bool dragged, bool changed, float newValue);
    void send (Control&, float normalised);
    void sendOnce (Control&, float normalised);

    params::ParameterGestureQueue& gestures;
    std::vector<Control> controls;
};
} // namespace asx::fw::ui
