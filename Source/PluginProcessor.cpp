#include "PluginProcessor.h"

#include "Parameters.h"
#include "PluginConfig.h"
#include "PluginEditor.h"

namespace
{
const juce::Identifier kStateTag      { "SimpleMeter3State" };
const juce::Identifier kStateVersion  { "stateVersion" };
const juce::Identifier kParamsTag     { "Parameters" };
const juce::Identifier kSettingsTag   { "MeterSettings" };
const juce::Identifier kImGuiTag      { "ImGui" };
const juce::Identifier kLayoutAttr    { "layout" };
} // namespace

//==============================================================================
Simplemeter3AudioProcessor::Simplemeter3AudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, kParamsTag, sm3::params::createLayout())
{
    applyMeasurementSettings (settings);
}

//==============================================================================
void Simplemeter3AudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    // In and out layouts match (isBusesLayoutSupported), so one description serves both meters.
    const auto set = getBusCount (true) > 0 ? getChannelLayoutOfBus (true, 0)
                                            : juce::AudioChannelSet::discreteChannels (getTotalNumOutputChannels());
    const auto info = sm3::describeLayout (set);

    meters[inputMeterIndex].prepare (sampleRate, getTotalNumInputChannels(), info.loudnessWeights.data());
    meters[outputMeterIndex].prepare (sampleRate, getTotalNumOutputChannels(), info.loudnessWeights.data());

    {
        const std::scoped_lock lock (channelLayoutMutex);
        channelLayout = info;
    }
    layoutGeneration.fetch_add (1, std::memory_order_release);
    wasPlaying = false; // the first block that is playing counts as a playback start
}

sm3::ChannelLayoutInfo Simplemeter3AudioProcessor::getLayoutInfo() const
{
    const std::scoped_lock lock (channelLayoutMutex);
    return channelLayout;
}

void Simplemeter3AudioProcessor::handleTransport() noexcept
{
    // Playback start = the host reports "playing" after it did not (or after prepareToPlay).
    // Hosts without transport information never trigger it. Loop wraps and seeks while
    // playing are not starts.
    bool playing = false;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            playing = position->getIsPlaying();

    if (playing && ! wasPlaying)
    {
        const bool holds = resetHoldsOnPlayback.load (std::memory_order_relaxed);
        const bool programme = resetLoudnessOnPlayback.load (std::memory_order_relaxed);
        for (auto& meter : meters)
        {
            if (holds)
                meter.resetHolds();
            if (programme)
                meter.resetLoudnessProgramme();
        }
    }
    wasPlaying = playing;
}

void Simplemeter3AudioProcessor::releaseResources()
{
    // The meter history is kept (it is reused by the next prepareToPlay).
}

bool Simplemeter3AudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    // The meters measure the same channels in and out, so the layouts must match,
    // and be enabled and no wider than the meters (sm3::config::kMaxChannels).
    return in == out && sm3::config::isSupportedChannelCount (out.size());
}

void Simplemeter3AudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    handleTransport(); // before measuring, so a reset applies from the first sample of playback

    meters[inputMeterIndex].process (buffer.getArrayOfReadPointers(), std::min (numIn, buffer.getNumChannels()), numSamples);

    // Audio processing goes here.

    meters[outputMeterIndex].process (buffer.getArrayOfReadPointers(), std::min (numOut, buffer.getNumChannels()), numSamples);
}

//==============================================================================
juce::AudioProcessorEditor* Simplemeter3AudioProcessor::createEditor()
{
    return new Simplemeter3AudioProcessorEditor (*this);
}

//==============================================================================
sm3::state::MeterSettings Simplemeter3AudioProcessor::getSettings() const
{
    const std::scoped_lock lock (settingsMutex);
    return settings;
}

void Simplemeter3AudioProcessor::setSettings (const sm3::state::MeterSettings& newSettings)
{
    const auto clean = newSettings.sanitised();
    {
        const std::scoped_lock lock (settingsMutex);
        settings = clean;
    }
    applyMeasurementSettings (clean);
}

void Simplemeter3AudioProcessor::applyMeasurementSettings (const sm3::state::MeterSettings& s) noexcept
{
    for (auto& meter : meters)
    {
        auto& level = meter.getLevel();
        level.setWindowMs (s.rmsWindowMs);
        level.setMode (s.rmsMode);
        level.setHistory (s.rmsHistory);
        meter.setMonoAsDualMono (s.monoAsDualMono);
    }
    meters[inputMeterIndex].setTruePeakEnabled (s.truePeakInput);
    meters[outputMeterIndex].setTruePeakEnabled (s.truePeakOutput);
    meters[inputMeterIndex].setLoudnessEnabled (s.loudnessInput);
    meters[outputMeterIndex].setLoudnessEnabled (s.loudnessOutput);
    resetHoldsOnPlayback.store (s.resetHoldsOnPlayback, std::memory_order_relaxed);
    resetLoudnessOnPlayback.store (s.resetLoudnessOnPlayback, std::memory_order_relaxed);
}

juce::String Simplemeter3AudioProcessor::getGuiLayout() const
{
    const std::scoped_lock lock (layoutMutex);
    return guiLayout;
}

void Simplemeter3AudioProcessor::setGuiLayout (const juce::String& layout)
{
    const std::scoped_lock lock (layoutMutex);
    guiLayout = layout;
}

//==============================================================================
void Simplemeter3AudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root (kStateTag);
    root.setAttribute (kStateVersion, sm3::state::MeterSettings::kVersion);

    if (auto paramsXml = params.copyState().createXml())
        root.addChildElement (paramsXml.release());

    auto* settingsXml = root.createNewChildElement (kSettingsTag);
    for (const auto& [key, value] : getSettings().toKeyValues())
        settingsXml->setAttribute (juce::Identifier (key.c_str()), value);

    root.createNewChildElement (kImGuiTag)->setAttribute (kLayoutAttr, getGuiLayout());

    copyXmlToBinary (root, destData);
}

void Simplemeter3AudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
    {
        DBG ("SimpleMeter3: state ignored (not valid XML)");
        return;
    }

    if (xml->getIntAttribute (kStateVersion, 0) > sm3::state::MeterSettings::kVersion)
    {
        DBG ("SimpleMeter3: state saved by a newer version; loading the settings it shares");
    }

    if (auto* p = xml->getChildByName (kParamsTag))
        params.replaceState (juce::ValueTree::fromXml (*p));

    // Missing keys keep their defaults; values are validated in fromKeyValues().
    const auto* s = xml->getChildByName (kSettingsTag);
    setSettings (sm3::state::MeterSettings::fromKeyValues ([s] (std::string_view key) -> std::optional<double> {
        const juce::String name (key.data(), key.size());
        if (s == nullptr || ! s->hasAttribute (name))
            return std::nullopt;
        return s->getDoubleAttribute (name);
    }));

    if (auto* gui = xml->getChildByName (kImGuiTag))
        setGuiLayout (gui->getStringAttribute (kLayoutAttr));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Simplemeter3AudioProcessor();
}
