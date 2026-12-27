#pragma once

#include "hud_core.hpp"
#include <optional>

namespace pl::log {
class Logger;
}

namespace hudkit {
void installAsync(pl::log::Logger &);
void uninstall();
bool isInstalled();
bool hudVisible();
bool supported(core::Part);
std::optional<core::Rect> vanillaRect(core::Part);
void setPlacement(core::Part, const core::Placement &);
void setDpad(bool on);
void setButtonsStill(bool on);
} // namespace hudkit
