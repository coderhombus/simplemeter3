/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "Meter.h"
//==============================================================================
/**
*/
class Simplemeter3AudioProcessor  : public juce::AudioProcessor
{
public:
    //==============================================================================
    Simplemeter3AudioProcessor();
    ~Simplemeter3AudioProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    Meter inputMeter, outputMeter;
    std::vector<Meter*> IOMeters = { &inputMeter, &outputMeter };
    
//    struct IOMeterWrapper{
//        std::vector<Meter*> IOMeters;
//        bool enableTicks;
//        float rmsWindowMS;
//        float skew;
//        float meterMin;
//        float meterMax;
//        int tickStep;
//    };
//    IOMeterWrapper IOMeterConfig;
    
    //==============================================================================
    juce::AudioProcessorValueTreeState params;
    
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
        {
            juce::AudioProcessorValueTreeState::ParameterLayout layout;
            
//            layout.add(std::make_unique<juce::AudioParameterFloat>("freq", "Frequency", juce::NormalisableRange<float>(0, 20000, 1, 0.4f), 440));
            layout.add(std::make_unique<juce::AudioParameterFloat>("meterRMS", "meterRMS", juce::NormalisableRange<float>(1, 5000, 1, 1.0f), 300.0f));
//
//            
            layout.add(std::make_unique<juce::AudioParameterFloat>("inputgain", "InputGain", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.001, 1.0f), 0.0f)); // resolution is 1 d.p more to prevent -0.00
//            layout.add(std::make_unique<juce::AudioParameterFloat>("outputgain", "OutputGain", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.001, 1.0f), 0.0f));
//            
            
            return layout;
        }
//    juce::AudioParameterFloat *freqParam, *inputGainParam, *outputGainParam;
//    juce::AudioParameterFloat *meterRMSParam, *meterSkewParam, *meterMinParam, *meterMaxParam, *meterTickStepParam;
    juce::AudioParameterFloat *meterRMSParam;
    
    
    //==============================================================================
    // saved layout for imgui. will be updated by gui thread periodically
    juce::String guiLayout;
    juce::CriticalSection guiLayoutLock;

    // allow editor to access private variables
    friend class ImguiteseteragainAudioProcessorEditor;

private:
    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Simplemeter3AudioProcessor)
};
