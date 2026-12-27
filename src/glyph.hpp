#pragma once

namespace hudkit {

// HUD layout frame icon (four corner brackets framing mini hearts/hunger bars and hotbar),
// drawn on keycap.hpp's 22x22 pixel grid inside x 5..17, y 4..16 without a fill.
inline constexpr const char *kEditorGlyph =
    "<path d=\""
    "M5 4h3v1H6v2H5z"
    "M14 4h3v3h-1V5h-2z"
    "M5 13h1v2h2v1H5z"
    "M16 13h1v3h-3v-1h2z"
    "M7 7h3v2H7z"
    "M12 7h3v2h-3z"
    "M7 11h8v2H7z\"/>";

}  // namespace hudkit
