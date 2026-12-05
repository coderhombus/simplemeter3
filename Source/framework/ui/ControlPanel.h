#pragma once

#include <string>
#include <vector>

struct ImVec2;

namespace asx::fw::ui
{
class ParameterControls;

/**
    One titled group of controls in a ControlPanel (e.g. "Input" with a gain knob).
    Render thread only. Write one for custom layouts; ParameterGroup covers the plain case.
*/
class ControlGroup
{
public:
    virtual ~ControlGroup() = default;

    virtual const char* title() const = 0;
    /** Width the group needs, in multiples of the font size. */
    virtual float widthInFontSizes() const = 0;
    virtual void draw (ParameterControls& controls) = 0;
};

/** A group that is just parameters, each shown as a knob, slider, toggle or choice. */
class ParameterGroup final : public ControlGroup
{
public:
    enum class Kind { knob, slider, toggle, choice };
    struct Item
    {
        const char* parameterId;
        Kind kind;
    };

    ParameterGroup (std::string title, std::vector<Item> items, float widthInFontSizes = 5.0f);

    const char* title() const override { return titleText.c_str(); }
    float widthInFontSizes() const override { return width; }
    void draw (ParameterControls& controls) override;

private:
    std::string titleText;
    std::vector<Item> items;
    float width;
};

/**
    The bottom panel: control groups side by side, left to right, in the order added; a
    horizontal scrollbar appears when they don't fit. Adding a feature's controls is one add().
    Groups are referenced, not owned: keep them alive as long as the panel (e.g. as members
    next to it).
*/
class ControlPanel
{
public:
    void add (ControlGroup& group) { groups.push_back (&group); }
    void draw (ParameterControls& controls, const ImVec2& size);

private:
    std::vector<ControlGroup*> groups;
};
} // namespace asx::fw::ui
