#include "PluginProcessor.h"

#include "app/Parameters.h"
#include "app/PluginEditor.h"
#include "app/PluginIdentity.h"
#include "meter/MeterConfig.h"

#include <utility>

namespace asx::app
{
namespace
{
/** Version of the saved state format: bump it when the meaning of a saved key changes. */
constexpr int kStateVersion = 1;
} // namespace

//==============================================================================
PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      meterSettingsStore ({}, [this] (const meter::MeterSettings& s) { meters.applySettings (s); }),
      params (*this, nullptr, "Parameters", params::createLayout()),
      stateSerializer (identity::stateTag(), kStateVersion),
      hostBypass (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "hostBypass", 1 }, "Host Bypass", false,
                                                              juce::AudioParameterBoolAttributes().withAutomatable (false)))
{
    meters.applySettings (meterSettingsStore.get());

    // This plugin's own processing goes here: core.add (feature); (none yet: a meter)
    channelStrip.bind (params);

    stateSerializer.addKeyValueSection ("MeterSettings", meterSettingsStore);
    stateSerializer.addSection ("Editor",
        [this] (juce::XmlElement& xml)
        {
            const auto editor = editorStateStore.get();
            fw::state::PluginStateSerializer::writeKeyValues (xml, editor.toKeyValues());
            xml.setAttribute ("layout", juce::String::fromUTF8 (editor.layout.c_str()));
            xml.setAttribute ("bottomTab", juce::String::fromUTF8 (editor.bottomTab.c_str()));
        },
        [this] (const juce::XmlElement* xml)
        {
            auto editor = fw::state::EditorState::fromKeyValues (fw::state::PluginStateSerializer::lookupIn (xml));
            if (xml != nullptr)
            {
                editor.layout = xml->getStringAttribute ("layout").toStdString();
                editor.bottomTab = xml->getStringAttribute ("bottomTab").toStdString();
            }
            editorStateStore.set (std::move (editor));
        });
}

//==============================================================================
void PluginProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // In and out layouts match (isBusesLayoutSupported), so one description serves both meters.
    const auto set = getBusCount (true) > 0 ? getChannelLayoutOfBus (true, 0)
                                            : juce::AudioChannelSet::discreteChannels (getTotalNumOutputChannels());
    meters.prepare (sampleRate, set, getTotalNumInputChannels(), getTotalNumOutputChannels());

    channelStrip.prepare ({ sampleRate, samplesPerBlock, getTotalNumOutputChannels() });
    setLatencySamples (channelStrip.latencySamples());
}

void PluginProcessor::reset()
{
    channelStrip.reset();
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

    if (hostBypass->get())
        channelStrip.processBypassed (buffer, numOut); // the host switched the plugin off
    else
        channelStrip.process (buffer, numOut);

    meters.processOutput (buffer, numOut);
}

//==============================================================================
juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

//==============================================================================
void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    stateSerializer.save (params, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    stateSerializer.load (params, data, sizeInBytes);
}

} // namespace asx::app

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new asx::app::PluginProcessor();
}
