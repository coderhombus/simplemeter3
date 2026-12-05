#include "PluginStateSerializer.h"

namespace asx::fw::state
{
namespace
{
const juce::Identifier kVersionAttribute { "stateVersion" };
} // namespace

PluginStateSerializer::PluginStateSerializer (juce::Identifier rootTagToUse, int versionToUse)
    : rootTag (std::move (rootTagToUse)), version (versionToUse)
{
}

void PluginStateSerializer::addSection (const juce::Identifier& name, Write write, Read read)
{
    sections.push_back ({ name, std::move (write), std::move (read) });
}

void PluginStateSerializer::save (juce::AudioProcessorValueTreeState& parameters, juce::MemoryBlock& destination) const
{
    juce::XmlElement root (rootTag);
    root.setAttribute (kVersionAttribute, version);

    if (auto parametersXml = parameters.copyState().createXml())
        root.addChildElement (parametersXml.release());

    for (const auto& section : sections)
        section.write (*root.createNewChildElement (section.name));

    juce::AudioProcessor::copyXmlToBinary (root, destination);
}

bool PluginStateSerializer::load (juce::AudioProcessorValueTreeState& parameters, const void* data, int sizeInBytes) const
{
    const auto xml = juce::AudioProcessor::getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (rootTag))
    {
        DBG ("state ignored (not a " << rootTag.toString() << " state)");
        return false;
    }

    if (xml->getIntAttribute (kVersionAttribute, 0) > version)
    {
        DBG ("state saved by a newer version; loading what this version understands");
    }

    if (auto* p = xml->getChildByName (parameters.state.getType()))
        parameters.replaceState (juce::ValueTree::fromXml (*p));

    for (const auto& section : sections)
        section.read (xml->getChildByName (section.name));

    return true;
}

void PluginStateSerializer::writeKeyValues (juce::XmlElement& xml, const KeyValues& values)
{
    for (const auto& [key, value] : values)
        xml.setAttribute (juce::Identifier (key.c_str()), value);
}

KeyLookup PluginStateSerializer::lookupIn (const juce::XmlElement* xml)
{
    return [xml] (std::string_view key) -> std::optional<double> {
        const juce::String name (key.data(), key.size());
        if (xml == nullptr || ! xml->hasAttribute (name))
            return std::nullopt;
        return xml->getDoubleAttribute (name);
    };
}
} // namespace asx::fw::state
