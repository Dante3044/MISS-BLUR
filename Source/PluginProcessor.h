#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

#include "Dsp/BlurEngine.h"

namespace ids
{
inline constexpr auto blur = "blur";
inline constexpr auto water = "water";
inline constexpr auto glass = "glass";
}

struct MeterPoint { float dry = 0.0f, wet = 0.0f; };

class MissBlurProcessor final : public juce::AudioProcessor
{
public:
    MissBlurProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override                               { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }
    const juce::String getName() const override         { return "MISS BLUR"; }
    bool acceptsMidi() const override                   { return false; }
    bool producesMidi() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 6.0; }
    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    bool popMeterPoint (MeterPoint&) noexcept;          // message thread only

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    BlurEngine engine;
    std::atomic<float>* blurValue = nullptr;
    std::atomic<float>* waterValue = nullptr;
    std::atomic<float>* glassValue = nullptr;

    static constexpr int fifoSize = 1024, chunkSize = 64;
    juce::AbstractFifo fifo { fifoSize };
    std::array<MeterPoint, fifoSize> fifoData {};
    MeterPoint pending;
    int pendingSamples = 0, samplesPerPoint = 480;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MissBlurProcessor)
};
