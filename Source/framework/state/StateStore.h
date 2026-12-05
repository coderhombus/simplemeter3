#pragma once

#include <functional>
#include <mutex>
#include <utility>

namespace asx::fw::state
{
/**
    A settings struct shared between threads: copied out under a short lock, changed by
    read-modify-write so two threads (e.g. the render thread editing settings and the message
    thread storing the window size) can't overwrite each other's changes.

    If T has `T sanitised() const`, every stored value goes through it. The optional onChange
    callback runs after each change, outside the lock, with the new value (e.g. to push
    measurement settings to the audio side through atomics).

    Message and render threads only: the lock may block, so never use it on the audio thread.
*/
template <typename T>
class StateStore
{
public:
    using OnChange = std::function<void (const T&)>;

    explicit StateStore (T initial = {}, OnChange onChangeToUse = {})
        : value (clean (std::move (initial))), onChange (std::move (onChangeToUse)) {}

    T get() const
    {
        const std::scoped_lock lock (mutex);
        return value;
    }

    void set (T newValue) { update ([&newValue] (T& v) { v = std::move (newValue); }); }

    template <typename Fn>
    void update (Fn&& modify)
    {
        T updated;
        {
            const std::scoped_lock lock (mutex);
            modify (value);
            value = clean (std::move (value));
            updated = value;
        }
        if (onChange)
            onChange (updated);
    }

    StateStore (const StateStore&) = delete;
    StateStore& operator= (const StateStore&) = delete;

private:
    static T clean (T v)
    {
        if constexpr (requires { v.sanitised(); })
            return v.sanitised();
        else
            return v;
    }

    mutable std::mutex mutex;
    T value;
    OnChange onChange;
};
} // namespace asx::fw::state
