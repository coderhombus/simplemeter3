#pragma once

#include <JuceHeader.h>

/**
    The plugin's identity in code. Everything here derives from the JucePlugin_ macros that
    the juce_plugin({...}) block in xmake.lua generates, so renaming the plugin there renames
    it everywhere. No other source file names the plugin.
*/
namespace asx::app::identity
{
/** Host-visible plugin name, e.g. "SimpleMeter3". */
inline juce::String name() { return JucePlugin_Name; }

/** Title of the main ImGui window (its dock tab). The "###main" suffix keeps the window's ID,
    and so its saved dock layout, independent of the visible name. */
inline const char* mainWindowTitle() { return JucePlugin_Name "###main"; }

/** Root element of the saved plugin state: the name with anything that isn't valid in an
    XML element name removed, plus "State" (e.g. "SimpleMeter3State"). */
inline juce::Identifier stateTag()
{
    static const juce::Identifier tag { name().retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") + "State" };
    return tag;
}

/** Prefix for environment variables and log lines: the name in upper case, letters and digits
    only (e.g. "SIMPLEMETER3"), so the frame log is SIMPLEMETER3_FRAME_LOG. */
inline juce::String envPrefix()
{
    return name().toUpperCase().retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
}

/** Reads <envPrefix>_<suffix> from the environment; empty when unset. */
inline juce::String environmentVariable (const char* suffix)
{
    return juce::SystemStats::getEnvironmentVariable (envPrefix() + "_" + suffix, {});
}
} // namespace asx::app::identity
