#include "PluginProcessor.h"

#include "app/Parameters.h"
#include "app/PluginEditor.h"
#include "app/PluginIdentity.h"
#include "meter/MeterConfig.h"

namespace asx::app
{
namespace
{
const juce::Identifier kStateVersion  { "stateVersion" };
const juce::Identifier kParamsTag     { "Parameters" };
const juce::Identifier kSettingsTag   { "MeterSettings" };
const juce::Identifier kImGuiTag      { "ImGui" };
const juce::Identifier kLayoutAttr    { "layout" };
} // namespace

//==============================================================================
PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, kParamsTag, asx::app::params::createLayout())
{
    meters.applySettings (settings);
}

//==============================================================================
void PluginProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    // In and out layouts match (isBusesLayoutSupported), so one description serves both meters.
    const auto set = getBusCount (true) > 0 ? getChannelLayoutOfBus (true, 0)
                                            : juce::AudioChannelSet::discreteChannels (getTotalNumOutputChannels());
    meters.prepare (sampleRate, set, getTotalNumInputChannels(), getTotalNumOutputChannels());
}

void PluginProcessor::releaseResources()
{
    // The meter history is kept (it is reused by the next prepareToPlay).
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    // The meters measure the same channels in and out, so the layouts must match,
    // and be enabled and no wider than the meters (meter::kMaxChannels).
    return in == out && meter::isSupportedChannelCount (out.size());
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    meters.handleTransport (getPlayHead()); // before measuring: a reset applies from the first sample of playback
    meters.processInput (buffer, numIn);

    // Audio processing goes here.

    meters.processOutput (buffer, numOut);
}

//==============================================================================
juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

//==============================================================================
meter::MeterSettings PluginProcessor::getSettings() const
{
    const std::scoped_lock lock (settingsMutex);
    return settings;
}

void PluginProcessor::setSettings (const meter::MeterSettings& newSettings)
{
    const auto clean = newSettings.sanitised();
    {
        const std::scoped_lock lock (settingsMutex);
        settings = clean;
    }
    meters.applySettings (clean);
}

juce::String PluginProcessor::getGuiLayout() const
{
    const std::scoped_lock lock (layoutMutex);
    return guiLayout;
}

void PluginProcessor::setGuiLayout (const juce::String& layout)
{
    const std::scoped_lock lock (layoutMutex);
    guiLayout = layout;
}

//==============================================================================
void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root (identity::stateTag());
    root.setAttribute (kStateVersion, meter::MeterSettings::kVersion);

    if (auto paramsXml = params.copyState().createXml())
        root.addChildElement (paramsXml.release());

    auto* settingsXml = root.createNewChildElement (kSettingsTag);
    for (const auto& [key, value] : getSettings().toKeyValues())
        settingsXml->setAttribute (juce::Identifier (key.c_str()), value);

    root.createNewChildElement (kImGuiTag)->setAttribute (kLayoutAttr, getGuiLayout());

    copyXmlToBinary (root, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
    {
        DBG (identity::name() << ": state ignored (not valid XML)");
        return;
    }

    if (xml->getIntAttribute (kStateVersion, 0) > meter::MeterSettings::kVersion)
    {
        DBG (identity::name() << ": state saved by a newer version; loading the settings it shares");
    }

    if (auto* p = xml->getChildByName (kParamsTag))
        params.replaceState (juce::ValueTree::fromXml (*p));

    // Missing keys keep their defaults; values are validated in fromKeyValues().
    const auto* s = xml->getChildByName (kSettingsTag);
    setSettings (meter::MeterSettings::fromKeyValues ([s] (std::string_view key) -> std::optional<double> {
        const juce::String name (key.data(), key.size());
        if (s == nullptr || ! s->hasAttribute (name))
            return std::nullopt;
        return s->getDoubleAttribute (name);
    }));

    if (auto* gui = xml->getChildByName (kImGuiTag))
        setGuiLayout (gui->getStringAttribute (kLayoutAttr));
}

} // namespace asx::app

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new asx::app::PluginProcessor();
}
