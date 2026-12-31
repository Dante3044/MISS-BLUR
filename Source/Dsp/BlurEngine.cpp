#include "BlurEngine.h"

#include <cmath>

namespace
{
constexpr float twoPi = juce::MathConstants<float>::twoPi;

constexpr std::array<std::array<float, 6>, 2> diffusionMs
{{ { 4.7f, 7.9f, 12.1f, 18.3f, 27.7f, 41.3f }, { 5.3f, 8.9f, 13.7f, 20.9f, 30.1f, 44.9f } }};
constexpr std::array<float, 4> tailMs { 53.3f, 67.1f, 83.9f, 101.7f };
constexpr std::array<std::array<float, 2>, 2> combHz
{{ { 1318.5f, 1975.5f }, { 1323.8f, 1983.4f } }};      // E6 / B6, detuned between sides

float onePole (float hz, double fs)     { return 1.0f - std::exp (-twoPi * hz / (float) fs); }

float softLimit (float x) noexcept
{
    constexpr float knee = 0.85f, ceiling = 0.98f;
    const float a = std::abs (x);
    return a <= knee ? x : std::copysign (knee + (ceiling - knee) * std::tanh ((a - knee) / (ceiling - knee)), x);
}

void advance (float& phase, float increment) noexcept
{
    phase += increment;
    phase -= std::floor (phase);
}
}

void BlurEngine::prepare (double sampleRate)
{
    fs = juce::jmax (8000.0, sampleRate);
    const float rate = (float) fs;
    const auto samples = [rate] (float ms) { return ms * 0.001f * rate; };

    for (size_t c = 0; c < 2; ++c)
    {
        auto& ch = channel[c];

        for (size_t i = 0; i < diffusers; ++i)
        {
            ch.diffusion[i].length = samples (diffusionMs[c][i]);
            ch.diffusion[i].line.prepare ((int) ch.diffusion[i].length + 4);
        }

        for (size_t i = 0; i < 2; ++i)
        {
            ch.shimmerSmear[i].length = samples (c == 0 ? 11.3f + 12.0f * (float) i : 13.1f + 14.0f * (float) i);
            ch.shimmerSmear[i].line.prepare ((int) ch.shimmerSmear[i].length + 4);
            ch.comb[i].prepare ((int) (rate / 1000.0f) + 8);
        }

        ch.chorus.prepare ((int) samples (12.0f));
        ch.pitch.prepare ((int) samples (60.0f));
        ch.wetHighPass.set (100.0f, rate);
        ch.shimmerHighPass.set (juce::jmin (1200.0f, rate * 0.2f), rate);
        ch.airHighPass.set (juce::jmin (3500.0f, rate * 0.3f), rate);
        ch.airCleanUp.set (juce::jmin (3500.0f, rate * 0.3f), rate);
    }

    for (size_t i = 0; i < tailLines; ++i)
    {
        tailLength[i] = samples (tailMs[i]);
        tail[i].prepare ((int) tailLength[i] + 32);
    }

    for (auto* s : { &blurSmoothed, &waterSmoothed, &glassSmoothed })
        s->reset (fs, 0.05);

    dampCoeff = onePole (juce::jmin (4500.0f, rate * 0.3f), fs);
    envCoeff = onePole (8.0f, fs);
    dcCoeff = 1.0f - onePole (10.0f, fs);
    reset();
}

void BlurEngine::reset()
{
    for (auto& ch : channel)
    {
        ch.wetHighPass.clear();
        ch.shimmerHighPass.clear();
        ch.airHighPass.clear();
        ch.airCleanUp.clear();
        ch.dcIn = ch.dcOut = ch.shimmerLow = 0.0f;
        for (auto& d : ch.diffusion)    d.line.clear();
        for (auto& d : ch.shimmerSmear) d.line.clear();
        for (auto& a : ch.disperser)    a.s1 = a.s2 = 0.0f;
        for (auto& d : ch.comb)         d.clear();
        ch.chorus.clear();
        ch.pitch.clear();
        ch.combLow = {};
    }

    for (auto& d : tail)
        d.clear();

    tailLow = {};
    midEnergy = sideEnergy = 0.0f;
    controlCounter = 0;
}

// Octave and fifth above, each read by two crossfading heads
float BlurEngine::shimmer (Channel& ch, float input, float phaseOffset) noexcept
{
    ch.pitch.push (input);
    const float window = 0.045f * (float) fs;
    float out = 0.0f;

    for (const auto& [basePhase, gain] : { std::pair<float, float> { pitchPhaseOctave, 0.65f },
                                           std::pair<float, float> { pitchPhaseFifth, 0.35f } })
    {
        for (int head = 0; head < 2; ++head)
        {
            float p = basePhase + phaseOffset + 0.5f * (float) head;
            p -= std::floor (p);
            const float fade = std::sin (juce::MathConstants<float>::pi * p);
            out += gain * fade * fade * ch.pitch.read (2.0f + (1.0f - p) * window);
        }
    }

    return out;
}

void BlurEngine::process (juce::AudioBuffer<float>& buffer, float blur, float water, float glass) noexcept
{
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numChannels == 0 || channel[0].pitch.data.empty())
        return;

    blurSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, blur));
    waterSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, water));
    glassSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, glass));

    const float rate = (float) fs;
    float* left = buffer.getWritePointer (0);
    float* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int n = 0; n < buffer.getNumSamples(); ++n)
    {
        const float b = blurSmoothed.getNextValue();
        const float w = waterSmoothed.getNextValue();
        const float g = glassSmoothed.getNextValue();

        advance (waterPhase, 0.17f / rate);
        advance (chorusPhase, 0.55f / rate);
        advance (driftPhase, 0.07f / rate);
        // ratio r: the read head moves (r - 1) samples faster than the write head
        advance (pitchPhaseOctave, 1.0f / (0.045f * rate));
        advance (pitchPhaseFifth, 0.5f / (0.045f * rate));

        // Each WATER stage glides down from near Nyquist, so it stays a true all-pass at any
        // setting (mixing an all-pass with its input would carve static notches).
        const float stages = w * (float) maxStages;

        if (controlCounter == 0)
        {
            for (size_t c = 0; c < 2; ++c)
                for (size_t i = 0; i < maxStages; ++i)
                {
                    const float position = (float) i / (float) (maxStages - 1);
                    const float lfo = std::sin (twoPi * (waterPhase + 0.25f * (float) c) + 0.15f * (float) i);
                    const float hz = 180.0f * std::pow (18.0f, position) * std::pow (2.0f, 0.6f * lfo);
                    const float amount = juce::jlimit (0.0f, 1.0f, stages - (float) i);
                    const float parked = rate * 0.45f;
                    const float target = juce::jmin (hz, rate * 0.4f);
                    channel[c].disperser[i].set (parked * std::pow (target / parked, amount), rate);
                }
        }
        controlCounter = (controlCounter + 1) % 32;

        const std::array<float, 2> in { left[n], right != nullptr ? right[n] : left[n] };
        std::array<float, 2> diffused {}, out {};

        // ---- BLUR: high-pass, DC block, diffusion ----
        for (size_t c = 0; c < 2; ++c)
        {
            auto& ch = channel[c];
            const float hp = ch.wetHighPass.process (in[c]);
            float x = hp - ch.dcIn + dcCoeff * ch.dcOut;
            ch.dcIn = hp;
            ch.dcOut = x;

            for (auto& d : ch.diffusion)
                x = d.process (x, 0.4f + 0.3f * b);

            diffused[c] = x;
        }

        // short damped 4-line network for the melting tail
        std::array<float, tailLines> read {};
        float sum = 0.0f;
        for (size_t i = 0; i < tailLines; ++i)
        {
            const float wobble = 6.0f * std::sin (twoPi * (driftPhase * (float) (i + 2) + 0.25f * (float) i));
            tailLow[i] += dampCoeff * (tail[i].read (tailLength[i] + wobble) - tailLow[i]);
            read[i] = tailLow[i];
            sum += read[i];
        }

        const float feedback = 0.45f + 0.43f * b;
        for (size_t i = 0; i < tailLines; ++i)
            tail[i].push (diffused[i % 2] * 0.5f + feedback * (read[i] - 0.5f * sum));

        const float dryGain = 1.0f - 0.65f * b;
        const float wetGain = 0.95f * std::sin (b * juce::MathConstants<float>::halfPi);

        for (size_t c = 0; c < 2; ++c)
        {
            auto& ch = channel[c];
            const float mixed = in[c] * dryGain + (diffused[c] * 0.7f + (read[c] + read[c + 2]) * 0.6f) * wetGain;

            // ---- WATER: all-pass disperser + micro chorus ----
            float x = mixed;

            for (size_t i = 0; i < maxStages; ++i)
            {
                const float y = ch.disperser[i].process (x);    // always run: no jumps when raised
                if ((float) i < stages)
                    x = y;
            }

            const float sweep = std::sin (twoPi * (chorusPhase + 0.25f * (float) c));
            const float delayed = ch.chorus.read ((6.0f + 2.2f * sweep) * 0.001f * rate);
            ch.chorus.push (x);
            x += 0.4f * w * (delayed - x);

            // ---- GLASS: shimmer, micro-tuned resonators, gentle excitation ----
            float crystal = ch.shimmerHighPass.process (x);
            float sparkle = shimmer (ch, crystal, 0.13f * (float) c);
            for (auto& d : ch.shimmerSmear)
                sparkle = d.process (sparkle, 0.6f);
            ch.shimmerLow += dampCoeff * (sparkle - ch.shimmerLow);

            float resonance = 0.0f;
            const float drift = 1.0f + 0.0008f * std::sin (twoPi * (driftPhase + 0.5f * (float) c));
            for (size_t i = 0; i < 2; ++i)
            {
                const float delayedComb = ch.comb[i].read (drift * rate / combHz[c][i]);
                ch.combLow[i] += 0.6f * (delayedComb - ch.combLow[i]);
                ch.comb[i].push (crystal * 0.45f + ch.combLow[i] * 0.55f);
                resonance += ch.combLow[i];
            }

            const float air = ch.airHighPass.process (x);
            const float harmonics = ch.airCleanUp.process (std::tanh (3.0f * air) * std::abs (air));

            out[c] = x + g * (0.55f * ch.shimmerLow + 0.12f * resonance + 0.5f * harmonics);
        }

        // ---- output: controlled width, correlation safety, soft limiter ----
        if (right != nullptr)
        {
            const float mid = 0.5f * (out[0] + out[1]);
            const float side = 0.5f * (out[0] - out[1]);
            midEnergy += envCoeff * (mid * mid - midEnergy);
            sideEnergy += envCoeff * (side * side - sideEnergy);

            float width = 1.0f + 0.35f * juce::jmax (b, w, 0.5f * g);
            const float safe = std::sqrt ((midEnergy + 1.0e-9f) / (sideEnergy + 1.0e-9f));
            width = juce::jmax (1.0f, juce::jmin (width, safe));

            left[n] = softLimit (mid + side * width);
            right[n] = softLimit (mid - side * width);
        }
        else
        {
            left[n] = softLimit (out[0]);    // summing both sides would cancel
        }
    }
}
