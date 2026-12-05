// Framework state (plain C++, no JUCE): EditorState and StateStore.

#include "framework/TestHarness.h"

#include "framework/state/EditorState.h"
#include "framework/state/StateStore.h"

#include <atomic>
#include <limits>
#include <map>
#include <string>
#include <thread>

namespace
{
using asx::fw::state::EditorState;
using asx::fw::state::KeyLookup;
using asx::fw::state::StateStore;

KeyLookup lookupIn (const std::map<std::string, double, std::less<>>& kv)
{
    return [&kv] (std::string_view key) -> std::optional<double> {
        if (auto it = kv.find (key); it != kv.end())
            return it->second;
        return std::nullopt;
    };
}
} // namespace

TEST_CASE ("EditorState: round trip, defaults and limits")
{
    EditorState s;
    s.width = 1000;
    s.height = 700;
    s.showTabBar = false;
    s.allowKeyboardInput = false;

    std::map<std::string, double, std::less<>> kv;
    for (const auto& [k, v] : s.toKeyValues())
        kv[k] = v;
    CHECK (EditorState::fromKeyValues (lookupIn (kv)) == s);

    CHECK (EditorState::fromKeyValues ({}) == EditorState {}); // no lookup: defaults

    const std::map<std::string, double, std::less<>> bad {
        { "width", 1.0e12 },                                       // absurd: ignored
        { "height", 10.0 },                                        // clamped to the minimum
        { "showTabBar", std::numeric_limits<double>::quiet_NaN() }, // not finite: ignored
    };
    const auto loaded = EditorState::fromKeyValues (lookupIn (bad));
    CHECK (loaded.width == EditorState {}.width);
    CHECK (loaded.height == EditorState::kMinHeight);
    CHECK (loaded.showTabBar == EditorState {}.showTabBar);
}

TEST_CASE ("StateStore: sanitises, notifies once per change, and keeps concurrent updates")
{
    int notified = 0;
    EditorState last;
    StateStore<EditorState> store ({}, [&] (const EditorState& s) { ++notified; last = s; });
    CHECK (notified == 0); // construction doesn't notify

    store.update ([] (EditorState& s) { s.width = 5; }); // below the minimum
    CHECK (store.get().width == EditorState::kMinWidth);
    CHECK (notified == 1);
    CHECK (last.width == EditorState::kMinWidth);

    // Two threads changing different fields: read-modify-write keeps both.
    StateStore<EditorState> shared;
    std::thread a ([&] { for (int i = 0; i < 2000; ++i) shared.update ([i] (EditorState& s) { s.width = 400 + i % 100; }); });
    std::thread b ([&] { for (int i = 0; i < 2000; ++i) shared.update ([] (EditorState& s) { s.showTabBar = false; }); });
    a.join();
    b.join();
    CHECK (shared.get().showTabBar == false);
    CHECK (shared.get().width >= 400);
}
