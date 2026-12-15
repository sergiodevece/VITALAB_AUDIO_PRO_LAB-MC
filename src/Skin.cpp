#include "Skin.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mc::skin
{
namespace
{
using P = juce::Point<float>;
using Gradient = juce::ColourGradient;
using Image = juce::Image;
using Byte = juce::uint8;

R centred (P p, float diameter)
{
    return R (diameter, diameter).withCentre (p);
}

Gradient vertical (R r, C top, C bottom)
{
    return { top, r.getTopLeft(), bottom, r.getBottomLeft(), false };
}

// Local, repeatable grain. It must not move when the window is resized.
float grain (std::uint32_t& seed)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float> (seed >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

// One piece of turned metal shared by all dials. The lamp reflections stay
// fixed in space when the pointer rotates. Coordinates use the scale's outer
// radius, so the collar, contact shadow and face always scale together.
Image turnedMetal()
{
    constexpr int size = 384;
    constexpr float scale = 2.0f / size;
    Image img (Image::ARGB, size, size, true);
    Image::BitmapData data (img, Image::BitmapData::writeOnly);
    std::uint32_t seed = 0x2840e261u;
    for (int j = 0; j < size; ++j)
    {
        const auto y = (static_cast<float> (j) + 0.5f) * scale - 1.0f;
        auto* row = reinterpret_cast<juce::PixelARGB*> (data.getLinePointer (j));
        for (int i = 0; i < size; ++i)
        {
            const auto x = (static_cast<float> (i) + 0.5f) * scale - 1.0f;
            const float r = std::sqrt (x * x + y * y);
            if (r > 0.816f)
            {
                // Offset shadow with an extended penumbra below the knob.
                const float dx = x - 0.018f, dy = y - 0.074f;
                const float edge = std::clamp ((0.998f - std::sqrt (dx * dx + dy * dy)) / 0.24f, 0.0f, 1.0f);
                row[i].setARGB (static_cast<Byte> (225.0f * edge * edge * (3.0f - 2.0f * edge)), 0, 0, 0);
                continue;
            }

            // The even image dimension puts the centre between four pixels.
            const float key = -(0.365f * x + 0.931f * y) / r;
            const float lit = std::max (0.0f, key);
            const float shine = key * key;
            const float highlight = shine * shine * shine * shine;
            float value;
            if (r < 0.675f)
            {
                // A broad pair of opposed highlights on the circular brushing,
                // plus fine concentric machining marks and a soft overhead light.
                const float glint = 12.0f * shine + 14.0f * highlight + 8.0f * highlight * highlight;
                const float rings = std::sin (r * 595.0f) + 0.6f * std::sin (r * 303.0f);
                value = 34.0f + glint * (0.98f + 0.34f * key) + 7.0f * lit
                        - 8.0f * y + rings + 2.5f * grain (seed);
            }
            else if (r < 0.702f)
            {
                const float bevel = 1.0f - std::abs (r - 0.686f) / 0.016f;
                value = 23.0f + lit * (47.0f + 86.0f * bevel) + 35.0f * highlight * lit;
            }
            else if (r < 0.741f)
            {
                value = 8.0f + 15.0f * lit; // inlaid scale channel
            }
            else if (r < 0.797f)
            {
                const float bevel = (0.797f - r) / 0.056f;
                value = 6.0f + lit * (20.0f + 39.0f * bevel) + 15.0f * highlight * lit;
            }
            else
            {
                value = 5.0f + 9.0f * lit;
            }
            const auto v = static_cast<Byte> (value);
            row[i].setARGB (255, static_cast<Byte> (v + 1), v, static_cast<Byte> (v - 1));
        }
    }
    return img;
}
} // namespace

Image texture (int w, int h)
{
    if (w <= 0 || h <= 0)
        return {};
    Image img (Image::ARGB, w, h, false);
    Image::BitmapData pixels (img, Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
    {
        auto seed = 0x3f79b68du ^ (0x9e3779b9u * static_cast<std::uint32_t> (y + 1));
        auto* row = reinterpret_cast<juce::PixelARGB*> (pixels.getLinePointer (y));
        const float rowBias = 0.5f * grain (seed);
        float streak = 2.0f * grain (seed);
        for (int x = 0; x < w; ++x)
        {
            const float noise = grain (seed);
            streak = 0.885f * streak + noise;
            const float v = rowBias + 0.85f * streak + 1.1f * noise;
            // Screen/black split keeps the overlay almost neutral on charcoal.
            if (v >= 0.0f)
            {
                const auto a = static_cast<Byte> (v * 1.22f + 0.5f);
                row[x].setARGB (a, a, a, a);
            }
            else
            {
                row[x].setARGB (static_cast<Byte> (-v * 8.7f + 0.5f), 0, 0, 0);
            }
        }
    }
    return img;
}

void knob (G& g, R r, float pos, C accent)
{
    const float d = std::min (r.getWidth(), r.getHeight());
    const auto c = r.getCentre();
    if (d < 4.0f || ! g.clipRegionIntersects (r.getSmallestIntegerContainer()))
        return;

    G::ScopedSaveState save (g);
    static const auto metal = turnedMetal();
    g.setOpacity (1.0f);
    g.drawImage (metal, centred (c, d));

    constexpr float end = juce::MathConstants<float>::pi * 0.75f;
    pos = std::isfinite (pos) ? std::clamp (pos, 0.0f, 1.0f) : 0.0f;
    const float angle = juce::jmap (pos, -end, end);
    const bool compact = d < 56.0f;
    const int divisions = compact ? 12 : 16;
    const float tick = std::max (0.96f, 0.0145f * d);
    auto radialLine = [&] (float a, float start, float stop, float width)
    {
        g.drawLine ({ c.getPointOnCircumference (start * d, a),
                      c.getPointOnCircumference (stop * d, a) }, width);
    };
    for (int i = 0; i <= divisions; ++i)
    {
        const auto a = juce::jmap (static_cast<float> (i) / static_cast<float> (divisions), -end, end);
        const bool major = (i % (divisions / 4)) == 0;
        g.setColour (C (major ? 0xfff8f6ef : compact ? 0xaacecbc8 : 0xe9efece8));
        radialLine (a, 0.436f, major ? 0.5f : 0.481f, major ? tick * 1.12f : tick);
    }

    if (pos > 0.0f)
    {
        const float radius = 0.36f * d;
        const float width = std::max (1.1f, 0.018f * d);
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, radius, radius, 0.0f, -end, angle, true);
        g.setColour (accent.withMultipliedAlpha (0.16f));
        g.strokePath (arc, juce::PathStrokeType (width * 2.7f));
        g.setColour (accent.interpolatedWith (C (0xfffefaf5), 0.25f));
        g.strokePath (arc, juce::PathStrokeType (width));
    }

    const float pointer = std::max (1.5f, d * 0.032f);
    g.setColour (C (0x8c060607));
    radialLine (angle, 0.113f, 0.368f, pointer * 1.58f);
    g.setColour (C (0xfffdfcf8));
    radialLine (angle, 0.122f, 0.364f, pointer);
}

void panel (G& g, R r, float radius, bool inset)
{
    if (r.isEmpty() || ! g.clipRegionIntersects (r.expanded (4.0f).getSmallestIntegerContainer()))
        return;
    G::ScopedSaveState save (g);
    if (! inset)
    {
        g.setColour (C (0x66000000));
        g.fillRoundedRectangle (r.translated (0.0f, 2.4f).expanded (1.6f), radius + 1.6f);
        g.setColour (C (0xb8000000));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f).expanded (0.6f), radius + 0.6f);
    }
    auto surface = vertical (r, C (inset ? 0xff0f0f10 : 0xff29282a),
                             C (inset ? 0xff101011 : 0xff171619));
    surface.addColour (0.12, C (inset ? 0xff151416 : 0xff1e1d1f));
    surface.addColour (0.67, C (inset ? 0xff121214 : 0xff19181a));
    g.setGradientFill (surface);
    g.fillRoundedRectangle (r, radius);
    auto rim = vertical (r, C (inset ? 0xff050506 : 0xff888686),
                         C (inset ? 0xff4a494b : 0xff3c3b3d));
    rim.addColour (0.08, C (inset ? 0xff1c1b1c : 0xff4a484b));
    rim.addColour (0.86, C (inset ? 0xff333235 : 0xff302f32));
    g.setGradientFill (rim);
    g.drawRoundedRectangle (r.reduced (0.5f), std::max (0.0f, radius - 0.5f), 1.0f);
}

void button (G& g, R r, C accent, bool pressed, bool hover)
{
    if (r.isEmpty() || ! g.clipRegionIntersects (r.expanded (3.0f).getSmallestIntegerContainer()))
        return;
    G::ScopedSaveState save (g);
    const float corner = std::min (5.0f, r.getHeight() * 0.16f);
    const bool lit = pressed && ! accent.isTransparent();
    g.setColour (C (0x5f000000));
    if (! pressed)
        g.fillRoundedRectangle (r.translated (0.0f, 1.7f).expanded (1.2f), corner + 1.0f);
    g.setColour (C (0xf0090809));
    g.fillRoundedRectangle (r.expanded (0.65f), corner + 0.65f);

    const C cap = accent.interpolatedWith (C (0xfff8f0db), 0.24f);
    auto surface = lit ? vertical (r, cap.brighter (0.24f), cap.darker (0.18f))
                       : pressed ? vertical (r, C (0xff0e0d0f), C (0xff28272a))
                                 : vertical (r, C (0xff424143), C (0xff151416));
    if (! pressed)
    {
        surface.addColour (0.15, C (0xff313032));
        surface.addColour (0.76, C (0xff1c1b1d));
        surface.addColour (0.94, C (0xff242325));
    }
    g.setGradientFill (surface);
    g.fillRoundedRectangle (r, corner);
    if (hover)
    {
        g.setColour (C (0x1afbf7f4));
        g.fillRoundedRectangle (r, corner);
    }
    auto rim = vertical (r, C (pressed ? 0xff494749 : 0xffaaa8a7),
                         C (pressed ? 0xff898687 : 0xff49474a));
    if (lit)
        rim = vertical (r, cap.brighter (0.5f), cap.darker (0.38f));
    if (hover && ! lit)
        rim = vertical (r, C (0xffe6e5e3), C (0xff8e888c));
    g.setGradientFill (rim);
    g.drawRoundedRectangle (r.reduced (0.45f), corner, 0.9f);
}

void led (G& g, R r, C colour, bool lit)
{
    const float d = std::min (r.getWidth(), r.getHeight());
    const auto c = r.getCentre();
    if (d < 2.0f || ! g.clipRegionIntersects (r.expanded (d).getSmallestIntegerContainer()))
        return;
    G::ScopedSaveState save (g);
    g.setGradientFill (vertical (r, C (0xff050505), C (0xff595857)));
    g.fillEllipse (centred (c, d));
    g.setColour (C (0xff0a0909));
    g.fillEllipse (centred (c, d * 0.89f));
    if (lit)
    {
        const float rad = d * 1.27f;
        Gradient glow (colour.withAlpha (0.63f), c, colour.withAlpha (0.0f), c.translated (rad, 0.0f), true);
        glow.addColour (0.52, colour.withAlpha (0.15f));
        g.setGradientFill (glow);
        g.fillEllipse (centred (c, rad * 2.0f));
    }
    const auto tint = lit ? colour : C (0xff48484a);
    auto point = c.translated (-0.065f * d, -0.084f * d);
    Gradient lens (tint.interpolatedWith (C (0xfffffef5), lit ? 0.55f : 0.08f),
                   point, tint.darker (lit ? 0.39f : 0.53f), point.translated (0.0f, 0.52f * d), true);
    lens.addColour (0.55, tint);
    g.setGradientFill (lens);
    g.fillEllipse (centred (c, 0.72f * d));
}

void screw (G& g, R r)
{
    const float d = std::min (r.getWidth(), r.getHeight());
    if (d < 3.0f || ! g.clipRegionIntersects (r.getSmallestIntegerContainer()))
        return;
    G::ScopedSaveState save (g);
    const auto c = r.getCentre();
    g.setGradientFill (vertical (r, C (0xff030303), C (0xff747171)));
    g.fillEllipse (centred (c, d));
    g.setColour (C (0xff060606));
    g.fillEllipse (centred (c, 0.91f * d));
    auto head = vertical (r, C (0xff484847), C (0xff191818));
    head.addColour (0.22, C (0xffb0afab));
    head.addColour (0.58, C (0xff292828));
    head.addColour (0.76, C (0xff111010));
    g.setGradientFill (head);
    g.fillEllipse (centred (c, 0.72f * d));
    const float tilt = (c.x > c.y ? -0.25f : 0.21f);
    for (float a : { tilt, tilt + juce::MathConstants<float>::halfPi })
    {
        const auto start = c.getPointOnCircumference (d * 0.26f, a);
        const auto stop = c.getPointOnCircumference (-d * 0.26f, a);
        g.setColour (C (0x80e7e5df));
        g.drawLine ({ start.translated (0.0f, d * 0.04f), stop.translated (0.0f, d * 0.04f) }, 0.13f * d);
        g.setColour (C (0xff070606));
        g.drawLine ({ start, stop }, 0.13f * d);
    }
}

void logo (G& g, R r)
{
    if (r.isEmpty() || ! g.clipRegionIntersects (r.getSmallestIntegerContainer()))
        return;
    G::ScopedSaveState save (g);
    juce::Path v;
    v.startNewSubPath (0, 0);
    v.lineTo (7, 0);
    v.lineTo (32, 41);
    v.lineTo (57, 0);
    v.lineTo (64, 0);
    v.lineTo (61, 4);
    v.lineTo (58, 4);
    v.lineTo (59, 6);
    v.lineTo (56, 10);
    v.lineTo (54, 10);
    v.lineTo (55, 12);
    v.lineTo (32, 50);
    v.lineTo (9, 12);
    v.lineTo (10, 10);
    v.lineTo (8, 10);
    v.lineTo (5, 6);
    v.lineTo (6, 4);
    v.lineTo (3, 4);
    v.closeSubPath();
    v.startNewSubPath (12, 0);
    v.lineTo (20, 0);
    v.lineTo (21, 3);
    v.lineTo (19, 3);
    v.lineTo (32, 23);
    v.lineTo (45, 3);
    v.lineTo (43, 3);
    v.lineTo (44, 0);
    v.lineTo (52, 0);
    v.lineTo (32, 32);
    v.closeSubPath();
    const auto t = v.getTransformToScaleToFit (r, true);
    g.setColour (C (0x78000000));
    g.fillPath (v, t.translated (0.0f, 1.3f));
    auto gold = vertical (r, C (0xffffedcf), C (0xffbeaa91));
    gold.addColour (0.46, C (0xffdacaac));
    gold.addColour (0.76, C (0xfff1debe));
    g.setGradientFill (gold);
    g.fillPath (v, t);
}
} // namespace mc::skin
