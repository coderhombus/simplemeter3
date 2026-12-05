#include "ImGuiJuceInput.h"

#include "third_party/imgui/imgui_internal.h" // ImGuiContext::IO (platform callbacks receive the context)

#include <cfloat>

// Per-thread current ImGui context (declared in framework/imgui/ImGuiUserConfig.h).
thread_local ImGuiContext* AsxImGuiTLS = nullptr;

namespace asx::fw
{
namespace
{
constexpr int kTimerHz = 60;

ImGuiKey toImGuiKey (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();

    if (code >= 'A' && code <= 'Z') return static_cast<ImGuiKey> (ImGuiKey_A + (code - 'A'));
    if (code >= 'a' && code <= 'z') return static_cast<ImGuiKey> (ImGuiKey_A + (code - 'a'));
    if (code >= '0' && code <= '9') return static_cast<ImGuiKey> (ImGuiKey_0 + (code - '0'));

    switch (code)
    {
        case '\'': return ImGuiKey_Apostrophe;
        case ',':  return ImGuiKey_Comma;
        case '-':  return ImGuiKey_Minus;
        case '.':  return ImGuiKey_Period;
        case '/':  return ImGuiKey_Slash;
        case ';':  return ImGuiKey_Semicolon;
        case '=':  return ImGuiKey_Equal;
        case '[':  return ImGuiKey_LeftBracket;
        case ']':  return ImGuiKey_RightBracket;
        case '\\': return ImGuiKey_Backslash;
        case '`':  return ImGuiKey_GraveAccent;
        default: break;
    }

    // JUCE's key codes are not constant expressions on every platform.
    using KP = juce::KeyPress;
    const std::pair<int, ImGuiKey> table[] = {
        { KP::spaceKey, ImGuiKey_Space },       { KP::escapeKey, ImGuiKey_Escape },
        { KP::returnKey, ImGuiKey_Enter },      { KP::tabKey, ImGuiKey_Tab },
        { KP::deleteKey, ImGuiKey_Delete },     { KP::backspaceKey, ImGuiKey_Backspace },
        { KP::insertKey, ImGuiKey_Insert },     { KP::upKey, ImGuiKey_UpArrow },
        { KP::downKey, ImGuiKey_DownArrow },    { KP::leftKey, ImGuiKey_LeftArrow },
        { KP::rightKey, ImGuiKey_RightArrow },  { KP::pageUpKey, ImGuiKey_PageUp },
        { KP::pageDownKey, ImGuiKey_PageDown }, { KP::homeKey, ImGuiKey_Home },
        { KP::endKey, ImGuiKey_End },
        { KP::F1Key, ImGuiKey_F1 },   { KP::F2Key, ImGuiKey_F2 },   { KP::F3Key, ImGuiKey_F3 },
        { KP::F4Key, ImGuiKey_F4 },   { KP::F5Key, ImGuiKey_F5 },   { KP::F6Key, ImGuiKey_F6 },
        { KP::F7Key, ImGuiKey_F7 },   { KP::F8Key, ImGuiKey_F8 },   { KP::F9Key, ImGuiKey_F9 },
        { KP::F10Key, ImGuiKey_F10 }, { KP::F11Key, ImGuiKey_F11 }, { KP::F12Key, ImGuiKey_F12 },
        { KP::numberPad0, ImGuiKey_Keypad0 }, { KP::numberPad1, ImGuiKey_Keypad1 },
        { KP::numberPad2, ImGuiKey_Keypad2 }, { KP::numberPad3, ImGuiKey_Keypad3 },
        { KP::numberPad4, ImGuiKey_Keypad4 }, { KP::numberPad5, ImGuiKey_Keypad5 },
        { KP::numberPad6, ImGuiKey_Keypad6 }, { KP::numberPad7, ImGuiKey_Keypad7 },
        { KP::numberPad8, ImGuiKey_Keypad8 }, { KP::numberPad9, ImGuiKey_Keypad9 },
        { KP::numberPadAdd, ImGuiKey_KeypadAdd },           { KP::numberPadSubtract, ImGuiKey_KeypadSubtract },
        { KP::numberPadMultiply, ImGuiKey_KeypadMultiply }, { KP::numberPadDivide, ImGuiKey_KeypadDivide },
        { KP::numberPadDecimalPoint, ImGuiKey_KeypadDecimal }, { KP::numberPadEquals, ImGuiKey_KeypadEqual },
    };
    for (const auto& [juceCode, imguiKey] : table)
        if (code == juceCode)
            return imguiKey;

    return ImGuiKey_None;
}

ImGuiMouseSource toImGuiSource (juce::MouseInputSource::InputSourceType type)
{
    switch (type)
    {
        case juce::MouseInputSource::InputSourceType::touch: return ImGuiMouseSource_TouchScreen;
        case juce::MouseInputSource::InputSourceType::pen:   return ImGuiMouseSource_Pen;
        case juce::MouseInputSource::InputSourceType::mouse:
        default:                                             return ImGuiMouseSource_Mouse;
    }
}

int buttonMask (juce::ModifierKeys mods)
{
    return (mods.isLeftButtonDown()   ? 1 << ImGuiMouseButton_Left   : 0)
         | (mods.isRightButtonDown()  ? 1 << ImGuiMouseButton_Right  : 0)
         | (mods.isMiddleButtonDown() ? 1 << ImGuiMouseButton_Middle : 0);
}

juce::MouseCursor::StandardCursorType toJuceCursor (ImGuiMouseCursor cursor)
{
    using C = juce::MouseCursor::StandardCursorType;
    switch (cursor)
    {
        case ImGuiMouseCursor_None:       return C::NoCursor;
        case ImGuiMouseCursor_TextInput:  return C::IBeamCursor;
        case ImGuiMouseCursor_ResizeAll:  return C::UpDownLeftRightResizeCursor;
        case ImGuiMouseCursor_ResizeNS:   return C::UpDownResizeCursor;
        case ImGuiMouseCursor_ResizeEW:   return C::LeftRightResizeCursor;
        case ImGuiMouseCursor_ResizeNESW: return C::BottomLeftCornerResizeCursor;
        case ImGuiMouseCursor_ResizeNWSE: return C::BottomRightCornerResizeCursor;
        case ImGuiMouseCursor_Hand:       return C::PointingHandCursor;
        case ImGuiMouseCursor_Arrow:
        default:                          return C::NormalCursor;
    }
}
} // namespace

//==============================================================================
ImGuiJuceInput::ImGuiJuceInput (juce::Component& ownerToUse, ImGuiContext& contextToUse)
    : owner (ownerToUse), context (contextToUse)
{
    JUCE_ASSERT_MESSAGE_THREAD

    ImGuiContext* const previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext (&context);
    auto& io = ImGui::GetIO();
    io.BackendPlatformName = "asx_imgui_juce";
    io.BackendPlatformUserData = this;
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
    auto& platformIO = ImGui::GetPlatformIO();
    platformIO.Platform_GetClipboardTextFn = &ImGuiJuceInput::getClipboardText;
    platformIO.Platform_SetClipboardTextFn = &ImGuiJuceInput::setClipboardText;
    ImGui::SetCurrentContext (previous);

    pending.reserve (256);
    draining.reserve (256);
    lastMods = juce::ModifierKeys::getCurrentModifiersRealtime().withoutMouseButtons();

    owner.addMouseListener (this, false);
    owner.addKeyListener (this);
    startTimerHz (kTimerHz);
}

ImGuiJuceInput::~ImGuiJuceInput()
{
    JUCE_ASSERT_MESSAGE_THREAD
    stopTimer();
    owner.removeKeyListener (this);
    owner.removeMouseListener (this);

    ImGuiContext* const previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext (&context);
    auto& io = ImGui::GetIO();
    io.BackendPlatformName = nullptr;
    io.BackendPlatformUserData = nullptr;
    auto& platformIO = ImGui::GetPlatformIO();
    platformIO.Platform_GetClipboardTextFn = nullptr;
    platformIO.Platform_SetClipboardTextFn = nullptr;
    ImGui::SetCurrentContext (previous == &context ? nullptr : previous);
}

//==============================================================================
void ImGuiJuceInput::newFrame (float displayWidth, float displayHeight, float framebufferScale)
{
    auto& io = ImGui::GetIO();
    jassert (ImGui::GetCurrentContext() == &context);

    io.DisplaySize = ImVec2 (displayWidth, displayHeight);
    io.DisplayFramebufferScale = ImVec2 (framebufferScale, framebufferScale);

    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const double dt = lastFrameSeconds > 0.0 ? now - lastFrameSeconds : 1.0 / 60.0;
    lastFrameSeconds = now;
    io.DeltaTime = static_cast<float> (juce::jlimit (1.0e-5, 1.0, dt)); // ImGui asserts on dt <= 0

    {
        const std::scoped_lock lock (queueMutex);
        draining.swap (pending);
    }

    // ImGui's input trickling only separates events of the *same* key across frames. If a
    // modifier is released in the same batch as a key press (fast chord, or a slow frame),
    // both would apply in one frame and Ctrl/Cmd+C would arrive as a plain C. So a modifier
    // change after a key press ends this frame's batch; the rest waits for the next frame.
    bool keyPressedThisFrame = false;
    std::size_t consumed = 0;

    for (; consumed < draining.size(); ++consumed)
    {
        const auto& e = draining[consumed];

        if (e.type == Event::Type::key)
        {
            const bool isModifier = (e.code & ImGuiMod_Mask_) != 0;
            if (isModifier && keyPressedThisFrame)
                break;
            if (! isModifier && e.down)
                keyPressedThisFrame = true;
        }

        switch (e.type)
        {
            case Event::Type::mousePos:
                io.AddMouseSourceEvent (e.source);
                io.AddMousePosEvent (e.x, e.y);
                break;
            case Event::Type::mouseButton:
                io.AddMouseSourceEvent (e.source);
                io.AddMouseButtonEvent (e.code, e.down);
                break;
            case Event::Type::mouseWheel:
                io.AddMouseWheelEvent (e.x, e.y);
                break;
            case Event::Type::key:
                io.AddKeyEvent (static_cast<ImGuiKey> (e.code), e.down);
                break;
            case Event::Type::character:
                if (io.WantTextInput)
                    io.AddInputCharacter (e.character);
                break;
        }
    }

    if (consumed < draining.size())
    {
        const std::scoped_lock lock (queueMutex);
        pending.insert (pending.begin(), draining.begin() + static_cast<std::ptrdiff_t> (consumed), draining.end());
    }
    draining.clear();
}

void ImGuiJuceInput::endFrame (bool allowKeyboardInput)
{
    wantedCursor.store (ImGui::GetMouseCursor(), std::memory_order_relaxed);
    wantsKeyboard.store (allowKeyboardInput, std::memory_order_relaxed);
    const auto& io = ImGui::GetIO();
    imguiWantsKeys.store (io.WantCaptureKeyboard || io.WantTextInput, std::memory_order_relaxed);
}

//==============================================================================
void ImGuiJuceInput::push (const Event& e)
{
    const std::scoped_lock lock (queueMutex);
    if (pending.size() < 4096) // the GL thread may be paused (editor hidden); don't grow without bound
        pending.push_back (e);
}

void ImGuiJuceInput::pushMousePos (const juce::MouseEvent& e)
{
    pushModifiers (e.mods);
    Event ev { Event::Type::mousePos };
    ev.x = e.position.x;
    ev.y = e.position.y;
    ev.source = toImGuiSource (e.source.getType());
    push (ev);
}

void ImGuiJuceInput::pushModifiers (juce::ModifierKeys mods)
{
    mods = mods.withoutMouseButtons();
    if (mods == lastMods)
        return;

    auto update = [&] (bool now, bool before, ImGuiKey key)
    {
        if (now != before)
        {
            Event ev { Event::Type::key };
            ev.code = key;
            ev.down = now;
            push (ev);
        }
    };

    update (mods.isShiftDown(), lastMods.isShiftDown(), ImGuiMod_Shift);
    update (mods.isAltDown(),   lastMods.isAltDown(),   ImGuiMod_Alt);
   #if JUCE_MAC
    update (mods.isCtrlDown(),    lastMods.isCtrlDown(),    ImGuiMod_Ctrl);
    update (mods.isCommandDown(), lastMods.isCommandDown(), ImGuiMod_Super);
   #else
    update (mods.isCtrlDown() || mods.isCommandDown(), lastMods.isCtrlDown() || lastMods.isCommandDown(), ImGuiMod_Ctrl);
   #endif
    lastMods = mods;
}

void ImGuiJuceInput::mouseMove (const juce::MouseEvent& e) { pushMousePos (e); }
void ImGuiJuceInput::mouseDrag (const juce::MouseEvent& e) { pushMousePos (e); }

void ImGuiJuceInput::mouseDown (const juce::MouseEvent& e)
{
    pushMousePos (e);
    const int pressed = buttonMask (e.mods) & ~buttonsDown;
    for (int b = 0; b < ImGuiMouseButton_COUNT; ++b)
    {
        if ((pressed & (1 << b)) == 0)
            continue;
        Event ev { Event::Type::mouseButton };
        ev.code = b;
        ev.down = true;
        ev.source = toImGuiSource (e.source.getType());
        push (ev);
    }
    buttonsDown |= pressed;
}

void ImGuiJuceInput::mouseUp (const juce::MouseEvent& e)
{
    pushMousePos (e);
    // e.mods still holds the released button; fall back to releasing everything we pressed.
    int released = buttonMask (e.mods) & buttonsDown;
    if (released == 0)
        released = buttonsDown;
    for (int b = 0; b < ImGuiMouseButton_COUNT; ++b)
    {
        if ((released & (1 << b)) == 0)
            continue;
        Event ev { Event::Type::mouseButton };
        ev.code = b;
        ev.down = false;
        ev.source = toImGuiSource (e.source.getType());
        push (ev);
    }
    buttonsDown &= ~released;
}

void ImGuiJuceInput::mouseExit (const juce::MouseEvent& e)
{
    if (buttonsDown != 0) // dragging outside: keep tracking
        return;
    Event ev { Event::Type::mousePos };
    ev.x = -FLT_MAX;
    ev.y = -FLT_MAX;
    ev.source = toImGuiSource (e.source.getType());
    push (ev);
}

void ImGuiJuceInput::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    pushModifiers (e.mods);
    Event ev { Event::Type::mouseWheel };
    ev.x = wheel.deltaX;
    ev.y = wheel.deltaY;
    push (ev);
}

//==============================================================================
bool ImGuiJuceInput::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (! wantsKeyboard.load (std::memory_order_relaxed))
        return false;

    pushModifiers (key.getModifiers());

    const bool isShortcut = key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown();
    DBG ("SimpleMeter3 key: " << key.getTextDescription()); // debug builds: shows whether the host forwards shortcuts

    // Paste: fetch the clipboard here, on the message thread, before ImGui asks for it.
    if (isShortcut && (key.getKeyCode() == 'V' || key.getKeyCode() == 'v'))
    {
        const auto text = juce::SystemClipboard::getTextFromClipboard().toStdString();
        const std::scoped_lock lock (queueMutex);
        clipboardForPaste = text;
    }

    const ImGuiKey imguiKey = toImGuiKey (key);
    if (imguiKey != ImGuiKey_None)
    {
        Event ev { Event::Type::key };
        ev.code = imguiKey;
        ev.down = true;
        push (ev);

        if (isShortcut)
        {
            // Shortcuts (Cmd/Ctrl + key) are a press, not a held key. macOS sends no key-up for
            // Cmd+key equivalents, so polling would keep the key "down" until Cmd is released and
            // a second Cmd+C / Cmd+V would not register. Release it right away instead; ImGui
            // trickles the down/up pair over two frames.
            ev.down = false;
            push (ev);
        }
        else
        {
            const bool alreadyDown = std::any_of (keysDown.begin(), keysDown.end(),
                                                  [&] (const juce::KeyPress& k) { return k.getKeyCode() == key.getKeyCode(); });
            if (! alreadyDown)
                keysDown.push_back (key);
        }
    }

    const auto ch = key.getTextCharacter();
    if (ch >= 32 && ch != 127 && ! isShortcut)
    {
        Event ev { Event::Type::character };
        ev.character = static_cast<unsigned int> (ch);
        push (ev);
    }

    // ImGui still sees every key (so its state stays consistent), but the key is only consumed
    // while ImGui is using the keyboard; otherwise the host gets it too.
    return imguiWantsKeys.load (std::memory_order_relaxed);
}

bool ImGuiJuceInput::keyStateChanged (bool, juce::Component*)
{
    // Consuming key state changes also stops the macOS alert sound on key presses.
    return wantsKeyboard.load (std::memory_order_relaxed) && imguiWantsKeys.load (std::memory_order_relaxed);
}

//==============================================================================
void ImGuiJuceInput::timerCallback()
{
    // Key releases: JUCE has no reliable key-up event inside plugin hosts, so poll.
    for (auto it = keysDown.begin(); it != keysDown.end();)
    {
        if (it->isCurrentlyDown())
        {
            ++it;
            continue;
        }
        Event ev { Event::Type::key };
        ev.code = toImGuiKey (*it);
        ev.down = false;
        push (ev);
        it = keysDown.erase (it);
    }

    pushModifiers (juce::ModifierKeys::getCurrentModifiersRealtime());

    const auto cursor = static_cast<ImGuiMouseCursor> (wantedCursor.load (std::memory_order_relaxed));
    if (cursor != appliedCursor)
    {
        appliedCursor = cursor;
        owner.setMouseCursor (toJuceCursor (cursor));
    }

    const int keyboard = wantsKeyboard.load (std::memory_order_relaxed) ? 1 : 0;
    if (keyboard != appliedKeyboardFocus)
    {
        appliedKeyboardFocus = keyboard;
        owner.setWantsKeyboardFocus (keyboard != 0);
    }

    if (clipboardRefreshRequested.exchange (false, std::memory_order_relaxed))
    {
        const auto text = juce::SystemClipboard::getTextFromClipboard().toStdString();
        const std::scoped_lock lock (queueMutex);
        clipboardForPaste = text;
    }

    std::string toCopy;
    bool copy = false;
    {
        const std::scoped_lock lock (queueMutex);
        if (hasClipboardToCopy)
        {
            toCopy.swap (clipboardToCopy);
            hasClipboardToCopy = false;
            copy = true;
        }
    }
    if (copy)
        juce::SystemClipboard::copyTextToClipboard (juce::String::fromUTF8 (toCopy.c_str()));
}

//==============================================================================
const char* ImGuiJuceInput::getClipboardText (ImGuiContext* ctx)
{
    auto* self = static_cast<ImGuiJuceInput*> (ctx->IO.BackendPlatformUserData);
    if (self == nullptr)
        return "";
    {
        const std::scoped_lock lock (self->queueMutex);
        self->clipboardReturned = self->clipboardForPaste;
    }
    return self->clipboardReturned.c_str();
}

void ImGuiJuceInput::setClipboardText (ImGuiContext* ctx, const char* text)
{
    auto* self = static_cast<ImGuiJuceInput*> (ctx->IO.BackendPlatformUserData);
    if (self == nullptr || text == nullptr)
        return;
    const std::scoped_lock lock (self->queueMutex);
    self->clipboardToCopy = text;
    self->clipboardForPaste = text; // pasting what was just copied works without a round trip
    self->hasClipboardToCopy = true;
}
void ImGuiJuceInput::requestClipboardRefreshForCurrentContext() noexcept
{
    if (ImGui::GetCurrentContext() == nullptr)
        return;
    if (auto* self = static_cast<ImGuiJuceInput*> (ImGui::GetIO().BackendPlatformUserData))
        self->requestClipboardRefresh();
}
} // namespace asx::fw
