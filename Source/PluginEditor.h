#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

#include "PluginProcessor.h"

class LiquidSphere final : public juce::Slider
{
public:
    explicit LiquidSphere (juce::Colour);
    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void setPhase (float newPhase)      { phase = newPhase; repaint(); }

private:
    juce::Colour liquid;
    float phase = 0.0f;
};

class WaveScreen final : public juce::Component
{
public:
    void push (MeterPoint);
    void animate (float blur, float water, float glass, float phase);
    void paint (juce::Graphics&) override;

private:
    static constexpr int length = 220;
    std::array<MeterPoint, length> history {};      // [0] = newest
    float blur = 0.0f, water = 0.0f, glass = 0.0f, phase = 0.0f;
};

// Fixed-size canvas (chassis pixels); the editor only scales it.
class MissBlurView final : public juce::Component,
                           private juce::Timer
{
public:
    static constexpr int width = 1226, height = 610;

    explicit MissBlurView (MissBlurProcessor&);
    void paint (juce::Graphics&) override;
    void advanceFrame();

private:
    void timerCallback() override       { advanceFrame(); }

    MissBlurProcessor& processor;
    juce::Image chassis;
    LiquidSphere blur, water, glass;
    WaveScreen screen;
    juce::AudioProcessorValueTreeState::SliderAttachment blurAttachment, waterAttachment, glassAttachment;
    float phase = 0.0f;
};

class MissBlurEditor final : public juce::AudioProcessorEditor
{
public:
    explicit MissBlurEditor (MissBlurProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

    MissBlurView view;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MissBlurEditor)
};
