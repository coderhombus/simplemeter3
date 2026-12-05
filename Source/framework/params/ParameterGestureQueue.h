#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <cstddef>

namespace asx::fw::params
{
/**
    Carries parameter edits from the UI (JUCE's OpenGL render thread) to the message thread,
    where they reach the parameter and the host: beginChangeGesture, setValueNotifyingHost,
    endChangeGesture, in the order the UI made them.

    Why: host wrappers differ in which thread they expect parameter notifications on; the
    message thread works with every host and format. The cost is up to one message-loop tick
    of delay (a few ms) between a drag and the host seeing it.

    Single producer (render thread), single consumer (message thread); fixed capacity, no
    allocation and no locks on either side. If the queue is full, value updates are dropped
    (the next frame sends the current value again); gesture begin/end are never dropped while
    there is room, and the capacity is far above what one frame produces.

    Owned by the editor; destroy it on the message thread after rendering has stopped.
*/
class ParameterGestureQueue final : private juce::AsyncUpdater
{
public:
    ParameterGestureQueue() = default;
    /** On the message thread (as in an editor), what is still queued reaches the host before the
        queue goes away. Anywhere else (tests) it is dropped. */
    ~ParameterGestureQueue() override
    {
        if (juce::MessageManager::existsAndIsCurrentThread())
            flush();
        cancelPendingUpdate();
    }

    /** Render thread. */
    void begin (juce::RangedAudioParameter& parameter) noexcept { push ({ &parameter, Type::begin, 0.0f }); }
    void set (juce::RangedAudioParameter& parameter, float normalisedValue) noexcept { push ({ &parameter, Type::set, normalisedValue }); }
    void end (juce::RangedAudioParameter& parameter) noexcept { push ({ &parameter, Type::end, 0.0f }); }

    /** Message thread: applies everything queued so far (also called by the async update). */
    void flush();

private:
    enum class Type { begin, set, end };
    struct Event
    {
        juce::RangedAudioParameter* parameter;
        Type type;
        float value;
    };

    void push (const Event& event) noexcept;
    void handleAsyncUpdate() override { flush(); }

    static constexpr std::size_t kCapacity = 1024;
    std::array<Event, kCapacity> events {};
    std::atomic<std::size_t> writeIndex { 0 }, readIndex { 0 };

    JUCE_DECLARE_NON_COPYABLE (ParameterGestureQueue)
};
} // namespace asx::fw::params
