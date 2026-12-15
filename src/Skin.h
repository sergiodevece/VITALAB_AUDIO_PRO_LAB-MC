#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace mc::skin
{
using R = juce::Rectangle<float>;
using G = juce::Graphics;
using C = juce::Colour;

// Coordinates are in the editor's logical pixels. The dial bounds include the
// 270-degree scale. The illuminated arc starts at the lower left.
void knob (G&, R squareIncludingTicks, float pos01, C accent);
void led (G&, R square, C colour, bool lit);
void screw (G&, R square);
void logo (G&, R bounds);
void panel (G&, R bounds, float radius, bool inset);

// A pressed button with a non-transparent accent needs a dark label.
void button (G&, R bounds, C accent, bool pressed, bool hover);

// Transparent brushed finish. Cache at editor size and composite once,
// after laying down the metalwork and before the lettering.
juce::Image texture (int w, int h);
} // namespace mc::skin
