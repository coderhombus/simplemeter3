#include "ParameterGestureQueue.h"

namespace asx::fw::params
{
void ParameterGestureQueue::push (const Event& event) noexcept
{
    const auto write = writeIndex.load (std::memory_order_relaxed);
    const auto read = readIndex.load (std::memory_order_acquire);
    if (write - read >= kCapacity)
    {
        jassert (event.type == Type::set); // a gesture begin/end was lost: the queue is far too small
        return;
    }

    events[write % kCapacity] = event;
    writeIndex.store (write + 1, std::memory_order_release);
    triggerAsyncUpdate(); // posts one message if none is pending; no allocation
}

void ParameterGestureQueue::flush()
{
    JUCE_ASSERT_MESSAGE_THREAD

    auto read = readIndex.load (std::memory_order_relaxed);
    const auto write = writeIndex.load (std::memory_order_acquire);
    for (; read != write; ++read)
    {
        const auto& e = events[read % kCapacity];
        switch (e.type)
        {
            case Type::begin: e.parameter->beginChangeGesture(); break;
            case Type::set:   e.parameter->setValueNotifyingHost (e.value); break;
            case Type::end:   e.parameter->endChangeGesture(); break;
        }
    }
    readIndex.store (read, std::memory_order_release);
}
} // namespace asx::fw::params
