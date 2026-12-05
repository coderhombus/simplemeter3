#pragma once

#include <JuceHeader.h>

#include "third_party/imgui/imgui.h"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

/**
    Dear ImGui platform layer for a JUCE component rendered with juce::OpenGLContext.
    Replaces the vendored imgui_impl_juce backend (see the audit, findings C2/H4/H5).

    Threading model
    ---------------
    - JUCE delivers mouse/keyboard events on the message thread. They are queued here
      (under a small mutex) and never touch ImGui directly.
    - newFrame() runs on the OpenGL render thread, right before ImGui::NewFrame(), and
      drains the queue into ImGuiIO. All ImGui calls therefore happen on one thread.
    - endFrame() publishes what ImGui wants (mouse cursor, keyboard focus) through atomics;
      a message-thread timer applies them to the component.
    - Clipboard: copies are applied on the message thread; for paste, the clipboard text is
      fetched on the message thread when Cmd/Ctrl+V is pressed (or on request) and handed to
      ImGui from there.
    - Keys are consumed only while ImGui is using the keyboard (a text field or widget is
      active). Otherwise keyPressed() returns false and the key goes on to the host, so host
      shortcuts keep working while the plugin window has focus.

    Lifetime: construct and destroy on the message thread, while the ImGuiContext exists and
    the GL context is not rendering (i.e. before OpenGLContext::attachTo / after detach).
    No callbacks outlive this object: the timer is stopped and listeners removed in the destructor.
*/
namespace asx::fw
{
class ImGuiJuceInput final : private juce::MouseListener,
                             private juce::KeyListener,
                             private juce::Timer
{
public:
    ImGuiJuceInput (juce::Component& owner, ImGuiContext& context);
    ~ImGuiJuceInput() override;

    /** GL thread: call with the context current, before ImGui::NewFrame(). */
    void newFrame (float displayWidth, float displayHeight, float framebufferScale);

    /** GL thread: call after ImGui::Render(). */
    void endFrame (bool allowKeyboardInput);

    /** Any thread: re-read the system clipboard on the message thread (within one timer tick),
        so ImGui::GetClipboardText() returns current text. Used before offering "Paste" in a
        menu, which doesn't depend on the host forwarding Cmd/Ctrl+V. */
    void requestClipboardRefresh() noexcept { clipboardRefreshRequested.store (true, std::memory_order_relaxed); }

    /** Render thread: requestClipboardRefresh() on the input layer of the current ImGui
        context, if it has one (widgets call this without knowing about the editor). */
    static void requestClipboardRefreshForCurrentContext() noexcept;

private:
    struct Event
    {
        enum class Type { mousePos, mouseButton, mouseWheel, key, character };
        Type type;
        float x = 0.0f, y = 0.0f;
        int code = 0;        // ImGuiMouseButton or ImGuiKey
        bool down = false;
        unsigned int character = 0;
        ImGuiMouseSource source = ImGuiMouseSource_Mouse;
    };

    // juce::MouseListener
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // juce::KeyListener
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    bool keyStateChanged (bool isKeyDown, juce::Component*) override;

    // juce::Timer (message thread): key releases, modifiers, cursor, clipboard, focus.
    void timerCallback() override;

    void push (const Event& e);
    void pushMousePos (const juce::MouseEvent& e);
    void pushModifiers (juce::ModifierKeys mods);

    static const char* getClipboardText (ImGuiContext* ctx);
    static void setClipboardText (ImGuiContext* ctx, const char* text);

    juce::Component& owner;
    ImGuiContext& context;

    std::mutex queueMutex;              // guards the members below
    std::vector<Event> pending;
    std::string clipboardForPaste;      // written on the message thread, read on the GL thread
    std::string clipboardToCopy;
    bool hasClipboardToCopy = false;

    // GL thread only
    std::vector<Event> draining;
    std::string clipboardReturned;
    double lastFrameSeconds = 0.0;

    // Message thread only
    std::vector<juce::KeyPress> keysDown;
    juce::ModifierKeys lastMods;
    int buttonsDown = 0;
    ImGuiMouseCursor appliedCursor = ImGuiMouseCursor_Arrow;
    int appliedKeyboardFocus = -1;

    // GL thread -> message thread
    std::atomic<int> wantedCursor { ImGuiMouseCursor_Arrow };
    std::atomic<bool> wantsKeyboard { true };     // user setting "Allow Keyboard Input"
    std::atomic<bool> imguiWantsKeys { false };   // a text field / widget is using the keyboard
    std::atomic<bool> clipboardRefreshRequested { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ImGuiJuceInput)
};
} // namespace asx::fw
