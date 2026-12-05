#pragma once

#include <JuceHeader.h>

#include "framework/state/KeyValues.h"
#include "framework/state/StateStore.h"

#include <functional>
#include <vector>

namespace asx::fw::state
{
/**
    One versioned save/load for a plugin's whole state: the parameters (APVTS) plus any number
    of named sections (settings, editor state). Sections are registered once, in the processor's
    constructor; getStateInformation / setStateInformation then call save() / load().

        <SimpleMeter3State stateVersion="1">
          <Parameters .../>                        APVTS state
          <MeterSettings rmsWindowMs="300" .../>   addKeyValueSection
          <Editor width="768" ...>layout</Editor>  addSection (custom)
        </SimpleMeter3State>

    Loading is forgiving: a missing section or key keeps its default, unknown keys are ignored,
    values are validated by the section (fromKeyValues / sanitised). There is no migration of
    older formats: bump the version when the meaning of a key changes.

    Message thread (the host calls get/setStateInformation there, or at least never on the audio thread).
*/
class PluginStateSerializer
{
public:
    using Write = std::function<void (juce::XmlElement&)>;
    using Read = std::function<void (const juce::XmlElement*)>; ///< nullptr: the section is missing

    PluginStateSerializer (juce::Identifier rootTag, int version);

    void addSection (const juce::Identifier& name, Write write, Read read);

    /** A section for a StateStore<T> whose T has toKeyValues() / fromKeyValues(). */
    template <typename T>
    void addKeyValueSection (const juce::Identifier& name, StateStore<T>& store)
    {
        addSection (name,
                    [&store] (juce::XmlElement& xml) { writeKeyValues (xml, store.get().toKeyValues()); },
                    [&store] (const juce::XmlElement* xml) { store.set (T::fromKeyValues (lookupIn (xml))); });
    }

    void save (juce::AudioProcessorValueTreeState& parameters, juce::MemoryBlock& destination) const;

    /** Returns false if the data is not a state of this plugin (nothing is changed then). */
    bool load (juce::AudioProcessorValueTreeState& parameters, const void* data, int sizeInBytes) const;

    static void writeKeyValues (juce::XmlElement& xml, const KeyValues& values);
    /** Lookup over an element's attributes; a null element finds nothing (all defaults). */
    static KeyLookup lookupIn (const juce::XmlElement* xml);

private:
    struct Section
    {
        juce::Identifier name;
        Write write;
        Read read;
    };

    juce::Identifier rootTag;
    int version;
    std::vector<Section> sections;
};
} // namespace asx::fw::state
