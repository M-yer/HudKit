#pragma once

#include <string>
#include <string_view>

// LeviLauncher's own keycap button look (22x22 pixel grid) as SVG, own artwork. `glyph` is SVG drawn inside x 5..17,
// y 4..16 without a fill. Usage: .styleColors(kKeycapClear, kKeycapClear, kKeycapClear) hides the launcher's flat box.
namespace keycap {

constexpr unsigned kClear = 0x01000000u;  // 0 would mean "use the preset colour"

inline std::string svg(std::string_view glyph, bool pressed) {
  const auto rect = [](int x, int y, int w, int h, const char *fill) {
    return "<rect x=\"" + std::to_string(x) + "\" y=\"" + std::to_string(y) + "\" width=\"" + std::to_string(w) +
           "\" height=\"" + std::to_string(h) + "\" fill=\"" + fill + "\"/>";
  };
  const int d = pressed ? 1 : 0;  // a pressed key sits one pixel lower
  const char *rim = pressed ? "#A8A8A8" : "#6A6A6A";
  std::string s = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 22 22\">";
  s += rect(1, d, 20, 22 - d, "#000000") + rect(0, 1 + d, 22, 20 - d, "#000000");
  s += rect(1, 1 + d, 20, 18, rim) + rect(1, 19 + d, 20, 2 - d, "#3A3A3C");
  s += rect(1, 1 + d, 1, 1, "#000000") + rect(20, 1 + d, 1, 1, "#000000");
  s += rect(4, 3 + d, 14, 14, "#828282") + rect(3, 4 + d, 16, 12, "#828282");
  s += "<g transform=\"translate(0 " + std::to_string(d) + ")\" fill=\"" + (pressed ? "#F0F0F0" : "#000000") + "\">";
  s += glyph;
  return s + "</g></svg>";
}

}  // namespace keycap
