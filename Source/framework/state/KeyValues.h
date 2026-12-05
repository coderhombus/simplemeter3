#pragma once

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
    Plain-C++ serialisation helpers for settings structs, so their validation and
    (de)serialisation can be unit-tested without JUCE. A settings struct provides

        KeyValues toKeyValues() const;
        static T fromKeyValues (const KeyLookup&);   // missing keys keep their defaults

    and PluginStateSerializer maps the pairs onto XML attributes.
*/
namespace asx::fw::state
{
using KeyValues = std::vector<std::pair<std::string, double>>;
using KeyLookup = std::function<std::optional<double> (std::string_view)>;

/** Reads typed values from a lookup; missing and non-finite values leave the target unchanged. */
class KeyReader
{
public:
    explicit KeyReader (const KeyLookup& lookupToUse) : lookup (lookupToUse) {}

    std::optional<double> get (std::string_view key) const
    {
        if (! lookup)
            return std::nullopt;
        if (auto v = lookup (key); v && std::isfinite (*v))
            return v;
        return std::nullopt;
    }

    void read (std::string_view key, float& out) const  { if (auto v = get (key)) out = static_cast<float> (*v); }
    void read (std::string_view key, bool& out) const   { if (auto v = get (key)) out = (*v != 0.0); }
    void read (std::string_view key, int& out) const
    {
        if (auto v = get (key); v && std::abs (*v) < 1.0e6)
            out = static_cast<int> (std::lround (*v));
    }

    /** An enum stored as its integer value; values outside [0, count) leave it unchanged. */
    template <typename Enum>
    void readEnum (std::string_view key, Enum& out, int count) const
    {
        if (auto v = get (key))
            if (const long i = std::lround (*v); i >= 0 && i < count)
                out = static_cast<Enum> (i);
    }

private:
    const KeyLookup& lookup;
};
} // namespace asx::fw::state
