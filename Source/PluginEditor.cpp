#include "PluginEditor.h"
#include <BinaryData.h>

#include <cmath>

namespace
{
const juce::Colour cyan (0xff6fe8f2), violet (0xffc58bf5), pink (0xffee6fd8);

// deterministic pseudo-random value in 0..1
float noise (int i, int salt)
{
    const float v = std::sin ((float) i * 12.9898f + (float) salt * 78.233f) * 43758.547f;
    return v - std::floor (v);
}
}

//==============================================================================
LiquidSphere::LiquidSphere (juce::Colour colour) : liquid (colour)
{
    setSliderStyle (juce::Slider::RotaryVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    setMouseDragSensitivity (200);
    setVelocityModeParameters (0.6, 1, 0.05, true, juce::ModifierKeys::shiftModifier);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

bool LiquidSphere::hitTest (int x, int y)
{
    return juce::Point<int> (x, y).getDistanceFrom (getLocalBounds().getCentre()) <= getWidth() / 2;
}

void LiquidSphere::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    const float value = (float) valueToProportionOfLength (getValue());
    juce::Path sphere;
    sphere.addEllipse (bounds);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (sphere);

        const float level = bounds.getBottom() - value * bounds.getHeight();
        const float swell = 3.2f * juce::jmin (1.0f, 6.0f * juce::jmin (value, 1.0f - value) + 0.15f);

        const auto wave = [&] (float offset, float speed)
        {
            juce::Path p;
            p.startNewSubPath (bounds.getX(), bounds.getBottom());

            for (float x = bounds.getX(); x <= bounds.getRight() + 2.0f; x += 2.0f)
                p.lineTo (x, level + swell * (std::sin (x * 0.11f + phase * speed + offset)
                                              + 0.5f * std::sin (x * 0.23f - phase * speed * 1.7f + offset)));

            p.lineTo (bounds.getRight() + 2.0f, bounds.getBottom());
            p.closeSubPath();
            return p;
        };

        if (value > 0.001f)
        {
            g.setColour (liquid.withAlpha (0.35f));
            g.fillPath (wave (2.1f, 0.8f));

            g.setGradientFill ({ liquid.withAlpha (0.55f), bounds.getCentreX(), level,
                                 liquid.darker (0.5f).withAlpha (0.95f), bounds.getCentreX(), bounds.getBottom(), false });
            const auto front = wave (0.0f, 1.0f);
            g.fillPath (front);
            g.setColour (liquid.brighter (0.9f).withAlpha (0.85f));
            g.strokePath (front, juce::PathStrokeType (1.2f));

            g.reduceClipRegion (front);
            for (int i = 0; i < 9; ++i)     // rising bubbles
            {
                float rise = phase * (0.05f + 0.05f * noise (i, 2)) + noise (i, 3);
                rise -= std::floor (rise);
                const float r = 1.0f + 2.5f * noise (i, 4);
                const float x = bounds.getX() + bounds.getWidth() * (0.15f + 0.7f * noise (i, 1))
                              + 2.0f * std::sin (phase + (float) i);
                const float y = bounds.getBottom() - rise * value * bounds.getHeight();
                g.setColour (juce::Colours::white.withAlpha (0.45f * (1.0f - rise)));
                g.drawEllipse (x - r, y - r, r * 2.0f, r * 2.0f, 1.0f);
            }
        }
    }

    // glass highlight and rim
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.45f), bounds.getCentreX(), bounds.getY() + 4.0f,
                         juce::Colours::white.withAlpha (0.0f), bounds.getCentreX(), bounds.getCentreY(), false });
    g.fillEllipse (bounds.getX() + 17.0f, bounds.getY() + 4.0f, bounds.getWidth() - 34.0f, bounds.getHeight() * 0.36f);
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.fillEllipse (bounds.getX() + 19.0f, bounds.getY() + 17.0f, 8.0f, 6.0f);
    g.setColour (liquid.brighter (0.4f).withAlpha (0.6f));
    g.drawEllipse (bounds.reduced (1.0f), 1.3f);

    const auto text = juce::String (juce::roundToInt (value * 100.0f)) + "%";
    g.setFont (juce::Font (juce::FontOptions (23.0f, juce::Font::bold)));
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawText (text, getLocalBounds().translated (1, 2), juce::Justification::centred);
    g.setColour (juce::Colours::white);
    g.drawText (text, getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
void WaveScreen::push (MeterPoint point)
{
    std::copy_backward (history.begin(), history.end() - 1, history.end());
    history.front() = point;
}

void WaveScreen::animate (float newBlur, float newWater, float newGlass, float newPhase)
{
    blur = newBlur;
    water = newWater;
    glass = newGlass;
    phase = newPhase;
    repaint();
}

void WaveScreen::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
    const float middle = area.getCentreY();
    const float step = area.getWidth() / (float) length;
    const float maxHalf = area.getHeight() * 0.42f;
    const auto shaped = [] (float v) { return std::sqrt (juce::jlimit (0.0f, 1.0f, v)); };

    // blurred wet envelope: the averaging radius grows with BLUR
    std::array<float, length> envelope {};
    const int radius = 2 + (int) (blur * 18.0f);
    for (int i = 0; i < length; ++i)
    {
        float sum = 0.0f;
        for (int k = i - radius; k <= i + radius; ++k)
            sum += shaped (history[(size_t) juce::jlimit (0, length - 1, k)].wet);

        envelope[(size_t) i] = sum / (float) (radius * 2 + 1);
    }

    const auto centre = [&] (int i, int layer)
    {
        const float age = (float) i / (float) length;
        return middle + std::sin ((float) i * 0.075f - phase * (1.0f + 0.3f * (float) layer) + 2.1f * (float) layer)
                            * water * 24.0f * age
               + (float) (layer - 1) * blur * 9.0f * age;
    };

    const std::array<juce::Colour, 3> colours { cyan, violet, pink };
    for (int layer = 0; layer < 3; ++layer)
        for (int soft = 0; soft < 3; ++soft)
        {
            juce::Path ribbon;
            const auto half = [&] (int i)
            {
                const float age = (float) i / (float) length;
                return envelope[(size_t) i] * maxHalf * (0.2f + blur * age) * (0.5f + 0.35f * (float) soft);
            };

            ribbon.startNewSubPath (area.getX(), centre (0, layer));
            for (int i = 1; i < length; ++i)
                ribbon.lineTo (area.getX() + (float) i * step, centre (i, layer) - half (i));
            for (int i = length - 1; i >= 0; --i)
                ribbon.lineTo (area.getX() + (float) i * step, centre (i, layer) + half (i));
            ribbon.closeSubPath();

            g.setGradientFill ({ colours[(size_t) layer].withAlpha (0.05f), area.getX(), middle,
                                 colours[(size_t) ((layer + 1) % 3)].withAlpha (0.09f + 0.14f * blur),
                                 area.getRight(), middle, false });
            g.fillPath (ribbon);
        }

    // dry peaks: newest at the left, dissolving with age
    for (int i = 0; i < length; ++i)
    {
        const float age = (float) i / (float) length;
        const float alpha = juce::jlimit (0.0f, 1.0f, 1.0f - age * (0.4f + 1.1f * blur));
        const float half = juce::jmax (0.6f, shaped (history[(size_t) i].dry) * maxHalf
                                                 * (0.65f + 0.35f * std::sin ((float) i * 2.4f)));
        g.setColour (cyan.interpolatedWith (violet, juce::jmin (1.0f, age * 2.2f)).withAlpha (alpha));
        g.fillRect (area.getX() + (float) i * step, middle - half, 1.6f, half * 2.0f);
    }

    const int sparkles = (int) (glass * 90.0f);
    for (int s = 0; s < sparkles; ++s)
    {
        const int i = (int) (noise (s, 5) * (float) (length - 1));
        const float strength = envelope[(size_t) i];
        if (strength < 0.03f)
            continue;

        const float twinkle = 0.5f + 0.5f * std::sin (phase * 3.0f + noise (s, 6) * 20.0f);
        const float y = centre (i, 1) + (noise (s, 7) - 0.5f) * maxHalf * (0.6f + strength);
        const float r = 0.6f + 1.6f * noise (s, 8) * twinkle;
        g.setColour (juce::Colours::white.withAlpha (juce::jmin (1.0f, strength * 2.0f) * twinkle));
        g.fillEllipse (area.getX() + (float) i * step - r, y - r, r * 2.0f, r * 2.0f);
    }
}

//==============================================================================
MissBlurView::MissBlurView (MissBlurProcessor& p)
    : processor (p),
      chassis (juce::ImageCache::getFromMemory (BinaryData::miss_blur_chassis_png,
                                                BinaryData::miss_blur_chassis_pngSize)),
      blur (juce::Colour (0xffe84fc8)),
      water (juce::Colour (0xff2fc3ee)),
      glass (juce::Colour (0xffc3cad6)),
      blurAttachment (p.apvts, ids::blur, blur),
      waterAttachment (p.apvts, ids::water, water),
      glassAttachment (p.apvts, ids::glass, glass)
{
    for (auto* c : std::initializer_list<juce::Component*> { &screen, &blur, &water, &glass })
        addAndMakeVisible (c);

    screen.setInterceptsMouseClicks (false, false);
    screen.setBounds (357, 224, 502, 164);
    blur.setBounds (434 - 45, 489 - 45, 90, 90);
    water.setBounds (608 - 45, 489 - 45, 90, 90);
    glass.setBounds (782 - 45, 489 - 45, 90, 90);

    setSize (width, height);
    advanceFrame();
    startTimerHz (30);
}

void MissBlurView::advanceFrame()
{
    MeterPoint point;
    while (processor.popMeterPoint (point))
        screen.push (point);

    phase += 0.11f;
    if (phase > 2000.0f * juce::MathConstants<float>::pi)
        phase = 0.0f;

    for (auto* sphere : { &blur, &water, &glass })
        sphere->setPhase (phase);

    screen.animate ((float) blur.getValue(), (float) water.getValue(), (float) glass.getValue(), phase);
}

void MissBlurView::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImageAt (chassis, 0, 0);
}

//==============================================================================
MissBlurEditor::MissBlurEditor (MissBlurProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    addAndMakeVisible (view);
    setResizable (true, false);
    setResizeLimits (MissBlurView::width / 2, MissBlurView::height / 2, MissBlurView::width, MissBlurView::height);
    getConstrainer()->setFixedAspectRatio ((double) MissBlurView::width / MissBlurView::height);
    setSize (858, 427);
}

void MissBlurEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff121019));
}

void MissBlurEditor::resized()
{
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) MissBlurView::width));
}
