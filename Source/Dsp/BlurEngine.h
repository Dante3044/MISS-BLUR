#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <vector>

// All memory is allocated in prepare(). process() is real-time safe.
class BlurEngine
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (juce::AudioBuffer<float>&, float blur, float water, float glass) noexcept;

private:
    struct Delay
    {
        std::vector<float> data;
        int position = 0;

        void prepare (int size)     { data.assign ((size_t) juce::jmax (4, size), 0.0f); position = 0; }
        void clear()                { std::fill (data.begin(), data.end(), 0.0f); }

        void push (float x) noexcept
        {
            data[(size_t) position] = x;
            position = (position + 1) % (int) data.size();
        }

        // delay in samples, 1 = the sample pushed last
        float read (float delay) const noexcept
        {
            const int size = (int) data.size();
            float p = (float) position - juce::jlimit (1.0f, (float) size - 2.0f, delay);
            if (p < 0.0f)
                p += (float) size;

            const int i = (int) p % size;
            const float f = p - (float) (int) p;
            return data[(size_t) i] + f * (data[(size_t) ((i + 1) % size)] - data[(size_t) i]);
        }
    };

    struct Diffuser     // Schroeder all-pass
    {
        Delay line;
        float length = 100.0f;

        float process (float x, float g) noexcept
        {
            const float delayed = line.read (length);
            const float v = x + g * delayed;
            line.push (v);
            return delayed - g * v;
        }
    };

    struct AllPass2     // 2nd order state-variable all-pass, stable under modulation
    {
        float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.4f, s1 = 0.0f, s2 = 0.0f;

        void set (float frequency, float sampleRate) noexcept
        {
            const float g = std::tan (juce::MathConstants<float>::pi * frequency / sampleRate);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        float process (float x) noexcept
        {
            const float v3 = x - s2;
            const float v1 = a1 * s1 + a2 * v3;
            const float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return x - 2.0f * k * v1;
        }
    };

    struct HighPass     // 2nd order Butterworth (state-variable)
    {
        AllPass2 core;

        void set (float frequency, float sampleRate) noexcept    { core.set (frequency, sampleRate); }
        void clear() noexcept                                    { core.s1 = core.s2 = 0.0f; }

        float process (float x) noexcept
        {
            const float v3 = x - core.s2;
            const float v1 = core.a1 * core.s1 + core.a2 * v3;
            const float v2 = core.s2 + core.a2 * core.s1 + core.a3 * v3;
            core.s1 = 2.0f * v1 - core.s1;
            core.s2 = 2.0f * v2 - core.s2;
            return x - core.k * v1 - v2;
        }
    };

    static constexpr int diffusers = 6, maxStages = 24, tailLines = 4;

    struct Channel
    {
        HighPass wetHighPass, shimmerHighPass, airHighPass, airCleanUp;
        float dcIn = 0.0f, dcOut = 0.0f, shimmerLow = 0.0f;
        std::array<Diffuser, diffusers> diffusion;
        std::array<AllPass2, maxStages> disperser;
        Delay chorus, pitch;
        std::array<Delay, 2> comb;
        std::array<float, 2> combLow {};
        std::array<Diffuser, 2> shimmerSmear;
    };

    float shimmer (Channel&, float input, float phaseOffset) noexcept;

    double fs = 48000.0;
    std::array<Channel, 2> channel;
    std::array<Delay, tailLines> tail;
    std::array<float, tailLines> tailLength {}, tailLow {};
    juce::SmoothedValue<float> blurSmoothed, waterSmoothed, glassSmoothed;

    float waterPhase = 0.0f, chorusPhase = 0.0f, driftPhase = 0.0f, pitchPhaseOctave = 0.0f, pitchPhaseFifth = 0.0f;
    float dampCoeff = 0.0f, envCoeff = 0.0f, dcCoeff = 0.995f;
    float midEnergy = 0.0f, sideEnergy = 0.0f;
    int controlCounter = 0;
};
