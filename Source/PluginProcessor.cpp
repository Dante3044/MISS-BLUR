#include "PluginProcessor.h"
#include "PluginEditor.h"

MissBlurProcessor::MissBlurProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MISS_BLUR", createLayout())
{
    blurValue = apvts.getRawParameterValue (ids::blur);
    waterValue = apvts.getRawParameterValue (ids::water);
    glassValue = apvts.getRawParameterValue (ids::glass);
}

juce::AudioProcessorValueTreeState::ParameterLayout MissBlurProcessor::createLayout()
{
    const auto percent = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; })
        .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue() / 100.0f; });

    const auto make = [&percent] (const char* id, const char* name, float initial)
    {
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                                                            juce::NormalisableRange<float> (0.0f, 1.0f), initial, percent);
    };

    return { make (ids::blur, "Blur", 0.50f), make (ids::water, "Water", 0.40f), make (ids::glass, "Glass", 0.35f) };
}

void MissBlurProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    samplesPerPoint = juce::jmax (chunkSize, (int) (sampleRate / 100.0));
    pending = {};
    pendingSamples = 0;
}

bool MissBlurProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
        && out == layouts.getMainInputChannelSet();
}

void MissBlurProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int channels = juce::jmin (2, buffer.getNumChannels());
    if (channels == 0)
        return;

    // small chunks so the dry peak can be measured before processing in place
    for (int start = 0; start < buffer.getNumSamples(); start += chunkSize)
    {
        const int length = juce::jmin (chunkSize, buffer.getNumSamples() - start);
        juce::AudioBuffer<float> chunk (buffer.getArrayOfWritePointers(), channels, start, length);

        pending.dry = juce::jmax (pending.dry, chunk.getMagnitude (0, length));
        engine.process (chunk, blurValue->load(), waterValue->load(), glassValue->load());
        pending.wet = juce::jmax (pending.wet, chunk.getMagnitude (0, length));

        pendingSamples += length;
        if (pendingSamples >= samplesPerPoint)
        {
            const auto scope = fifo.write (juce::jmin (1, fifo.getFreeSpace()));
            if (scope.blockSize1 > 0)
                fifoData[(size_t) scope.startIndex1] = pending;

            pending = {};
            pendingSamples = 0;
        }
    }
}

bool MissBlurProcessor::popMeterPoint (MeterPoint& point) noexcept
{
    const auto scope = fifo.read (juce::jmin (1, fifo.getNumReady()));
    if (scope.blockSize1 == 0)
        return false;

    point = fifoData[(size_t) scope.startIndex1];
    return true;
}

juce::AudioProcessorEditor* MissBlurProcessor::createEditor()
{
    return new MissBlurEditor (*this);
}

void MissBlurProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void MissBlurProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MissBlurProcessor();
}
