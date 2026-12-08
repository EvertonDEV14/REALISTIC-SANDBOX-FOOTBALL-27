#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "app/Dialogs.hpp"
#include "core/Color.hpp"

namespace rsf {

// Labelled swatch showing a color and its hex code. Returns true when it is
// activated (click, Enter or A): the caller then opens makeColorPicker.
bool colorField(WidgetId id, Rectangle r, std::string_view label, Rgb value, bool enabled = true);

// Modal color picker: saturation/value square, hue bar, H/S/V sliders (for
// keyboard and gamepad), hex code and swatches. `suggestions` (club colors...)
// are shown above the standard palette. `onApply` runs when confirmed.
std::unique_ptr<Dialog> makeColorPicker(std::string title, Rgb initial, std::function<void(Rgb)> onApply,
                                        std::vector<Rgb> suggestions = {});

// HSV helpers (h 0..360, s and v 0..1).
void rgbToHsv(Rgb c, float& h, float& s, float& v);
Rgb hsvToRgb(float h, float s, float v);

}  // namespace rsf
