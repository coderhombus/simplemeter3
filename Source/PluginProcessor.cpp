/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
Simplemeter3AudioProcessor::Simplemeter3AudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       )
#endif
, inputMeter("Input"), outputMeter("Output")
//, params{*this, nullptr, "Parameters", createParameterLayout()}
, params{*this, nullptr, ProjectInfo::projectName, createParameterLayout()}
{
//    freqParam = dynamic_cast<juce::AudioParameterFloat*>(params.getParameter("freq"));
    meterRMSParam = dynamic_cast<juce::AudioParameterFloat*>(params.getParameter("meterRMS"));
//    inputGainParam = dynamic_cast<juce::AudioParameterFloat*>(params.getParameter("inputgain"));
//    outputGainParam = dynamic_cast<juce::AudioParameterFloat*>(params.getParameter("outputgain"));
}

Simplemeter3AudioProcessor::~Simplemeter3AudioProcessor()
{
}

//==============================================================================
const juce::String Simplemeter3AudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool Simplemeter3AudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool Simplemeter3AudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool Simplemeter3AudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double Simplemeter3AudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int Simplemeter3AudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int Simplemeter3AudioProcessor::getCurrentProgram()
{
    return 0;
}

void Simplemeter3AudioProcessor::setCurrentProgram (int index)
{
}

const juce::String Simplemeter3AudioProcessor::getProgramName (int index)
{
    return {};
}

void Simplemeter3AudioProcessor::changeProgramName (int index, const juce::String& newName)
{
}

//==============================================================================
void Simplemeter3AudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    
    inputMeter.reset();
    outputMeter.reset();
    float rmsWindowSize = meterRMSParam->get();
    inputMeter.prepare(sampleRate, getTotalNumInputChannels(), samplesPerBlock, rmsWindowSize);
    outputMeter.prepare(sampleRate, getTotalNumInputChannels(), samplesPerBlock, rmsWindowSize);
    // Use this method as the place to do any pre-playback
    // initialisation that you need..
}

void Simplemeter3AudioProcessor::releaseResources()
{
    inputMeter.reset();
    outputMeter.reset();
    // When playback stops, you can use this as an opportunity to free up any
    // spare memory, etc.
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool Simplemeter3AudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    // Some plugin hosts, such as certain GarageBand versions, will only
    // load plugins that support stereo bus layouts.
//    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
//     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
//        return false;

    // This checks if the input layout matches the output layout
   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
  #endif
}
#endif

void Simplemeter3AudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // In case we have more outputs than inputs, this code clears any output
    // channels that didn't contain input data, (because these aren't
    // guaranteed to be empty - they may contain garbage).
    // This is here to avoid people getting screaming feedback
    // when they first compile a plugin, but obviously you don't need to keep
    // this code if your algorithm always overwrites all the output channels.
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    inputMeter.process(buffer);
    outputMeter.process(buffer);
    // This is the place where you'd normally do the guts of your plugin's
    // audio processing...
    // Make sure to reset the state if your inner loop is processing
    // the samples and the outer loop is handling the channels.
    // Alternatively, you can process the samples with the channels
    // interleaved by keeping the same state.
//    for (int channel = 0; channel < totalNumInputChannels; ++channel)
//    {
//        auto* channelData = buffer.getWritePointer (channel);
//
//        // ..do something to the data...
//    }
}

//==============================================================================
bool Simplemeter3AudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* Simplemeter3AudioProcessor::createEditor()
{
    return new Simplemeter3AudioProcessorEditor (*this);
}

//==============================================================================
void Simplemeter3AudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
  auto xml = std::make_unique<juce::XmlElement>("State");

  // audio plugin parameters
  if (auto apxml = params.copyState().createXml())
    xml->prependChildElement(apxml.release());

  // gui layout
  auto guixml = xml->createNewChildElement("ImGui");
  {
    const juce::ScopedLock lk(guiLayoutLock);
    guixml->setAttribute("layout", this->guiLayout);
  }

  // custom parameters
//  auto cpxml = xml->createNewChildElement("CustomParams");
//  cpxml->setAttribute("gain", gain.load());

  copyXmlToBinary(*xml, destData);
//  DBG("Serialized State XML:\n" << xml->toString());
}

void Simplemeter3AudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    DBG("Setting...");
  auto xml = getXmlFromBinary(data, sizeInBytes);
    
  if (!xml)
    {
        DBG("Setting...nothing found");
        return;
    }

  // audio plugin parameters
  if (auto e = xml->getChildByName(params.state.getType()))
    params.replaceState(juce::ValueTree::fromXml(*e));

  // gui layout
  if (auto e = xml->getChildByName("ImGui")) {
    if (e->hasAttribute("layout")) {
      juce::String layout = e->getStringAttribute("layout");
      {
        const juce::ScopedLock lk(guiLayoutLock);
        this->guiLayout = layout;
      }
    }
  }

    // custom parameters root
  if (auto cpe = xml->getChildByName("CustomParams")) {
//      if (cpe->hasAttribute("gain"))
//          gain = (float)cpe->getDoubleAttribute("gain");
  }
            
//    DBG("Loaded State XML:\n" << xml->toString());
}


//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Simplemeter3AudioProcessor();
}
