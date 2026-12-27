#pragma once

#include "hud_core.hpp"

#include <pl/Input.hpp>
#include <pl/ModMenu.hpp>

#include <array>
#include <functional>
#include <mutex>
#include <vector>

namespace hudkit {

inline constexpr const char *kModuleId = "hudkit.main";
inline constexpr const char *kButtonId = "hudkit.editor";
inline constexpr const char *kFontId = "hudkit.font";

// In-game HUD editor overlay: dimmed backdrop, labelled draggable/resizable boxes, snap guides, and Minecraft-style panel.
class Editor {
public:
  using Placements = std::array<core::Placement, core::kPartCount>;
  using SaveCallback = std::function<void(const Placements &)>;
  using RedrawCallback = std::function<void()>;

  void setCallbacks(SaveCallback onSave, RedrawCallback onRedraw);

  // Opens the editor for all supported parts.
  // Returns false if the HUD is not currently visible.
  bool open(const Placements &currentPlacements, bool useDpad);

  // Closes safely if open, keeping and saving any edits made so far.
  bool closeSafely();

  bool isOpen() const;
  bool grid() const;
  void setGrid(bool on);

  // Synchronizes live placements when changed externally (e.g., "Reset all" from menu).
  void syncPlacements(const Placements &placements, bool useDpad);

  // Periodic check (called by watcher thread): closes safely when HUD hides, refreshes on resize.
  void tick(bool useDpad);

  // Consumes all touches while open; consumes none once closed.
  bool onTouch(const pl::input::TouchEvent &event);

  // Appends the editor overlay draw commands (called while open).
  void appendDrawCommands(std::vector<pl::modmenu::DrawCommand> &out) const;

private:
  void refreshPartsLocked(bool useDpad, float sw, float sh);
  static void pushLivePlacement(core::Part part, const core::Placement &placement);
  static void pushAllLivePlacements(const Placements &placements);

  mutable std::mutex mutex_;
  core::EditorState state_;
  SaveCallback onSave_;
  RedrawCallback onRedraw_;
};

}  // namespace hudkit
