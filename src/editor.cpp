#include "editor.hpp"
#include "hud_hooks.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace hudkit {
namespace {

using pl::modmenu::DrawCommand;
using pl::modmenu::DrawCommandType;

// Bright, clear Minecraft-inspired ARGB palette.
constexpr uint32_t kBackdrop = 0x8C0E1318u;
constexpr uint32_t kBoxFill = 0x401D242Cu;
constexpr uint32_t kBoxBorderOuter = 0xDD080A0Du;
constexpr uint32_t kBoxBorderInner = 0xE6DCE6F0u;

constexpr uint32_t kSelFill = 0x4236D968u;
constexpr uint32_t kSelBorderOuter = 0xEE07140Au;
constexpr uint32_t kSelBorderInner = 0xFF55FF55u;
constexpr uint32_t kSelRim = 0x99CCFFCCu;

constexpr uint32_t kLabelBg = 0xD815191Eu;
constexpr uint32_t kLabelSelBg = 0xE816331Du;
constexpr uint32_t kTextWhite = 0xFFFFFFFFu;
constexpr uint32_t kTextGold = 0xFFFFE55Cu;
constexpr uint32_t kTextShadow = 0xCC000000u;

constexpr uint32_t kGridLine = 0x40FFFFFFu;
constexpr uint32_t kGridCentre = 0xC055FFFFu;

constexpr uint32_t kPanelBg = 0xF02A2F37u;
constexpr uint32_t kPanelHi = 0xFF4D5666u;
constexpr uint32_t kPanelLo = 0xFF171A1Fu;
constexpr uint32_t kPanelBorder = 0xFF090B0Eu;

constexpr uint32_t kBtnNormal = 0xFF6B7380u;
constexpr uint32_t kBtnNormalHi = 0xFF939CA8u;
constexpr uint32_t kBtnNormalLo = 0xFF434952u;
constexpr uint32_t kBtnPressed = 0xFF4B515Cu;

constexpr uint32_t kBtnResetHi = 0xFFE3B857u;

constexpr uint32_t kBtnDanger = 0xFF9E3B3Bu;
constexpr uint32_t kBtnDangerHi = 0xFFC96060u;
constexpr uint32_t kBtnDangerLo = 0xFF632121u;
constexpr uint32_t kBtnDangerPressed = 0xFF752929u;

constexpr uint32_t kBtnDone = 0xFF3C8527u;
constexpr uint32_t kBtnDoneHi = 0xFF62BA49u;
constexpr uint32_t kBtnDoneLo = 0xFF235216u;
constexpr uint32_t kBtnDonePressed = 0xFF2D661Du;

constexpr uint32_t kReadoutBg = 0xFF15191Eu;

constexpr uint32_t kHandleFill = 0xFF55FF55u;
constexpr uint32_t kHandleActive = 0xFFFFFF55u;
constexpr uint32_t kHandleHi = 0xCCFFFFFFu;
constexpr uint32_t kHandleLo = 0xCC1E6E26u;

void addRectFilled(std::vector<DrawCommand> &out, float x, float y, float w, float h, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  DrawCommand cmd;
  cmd.type = DrawCommandType::RectFilled;
  cmd.x = std::round(x);
  cmd.y = std::round(y);
  cmd.w = std::max(1.0f, std::round(w));
  cmd.h = std::max(1.0f, std::round(h));
  cmd.color = color;
  out.push_back(std::move(cmd));
}

void addOutline(std::vector<DrawCommand> &out, float x, float y, float w, float h, float t, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f || t <= 0.0f) return;
  addRectFilled(out, x, y, w, t, color);
  addRectFilled(out, x, y + h - t, w, t, color);
  addRectFilled(out, x, y + t, t, std::max(0.0f, h - 2.0f * t), color);
  addRectFilled(out, x + w - t, y + t, t, std::max(0.0f, h - 2.0f * t), color);
}

void addCenteredText(std::vector<DrawCommand> &out, float cx, float cy, float size, uint32_t color, std::string text) {
  const float baseline = std::round(cy + size * 0.34f);
  const float shadowOff = std::max(1.0f, std::round(size * 0.08f));
  DrawCommand shadow;
  shadow.type = DrawCommandType::Text;
  shadow.x = std::round(cx + shadowOff);
  shadow.y = baseline + shadowOff;
  shadow.w = -2.0f;  // centred text
  shadow.size = size;
  shadow.color = kTextShadow;
  shadow.text = text;
  shadow.fontId = kFontId;
  out.push_back(std::move(shadow));

  DrawCommand cmd;
  cmd.type = DrawCommandType::Text;
  cmd.x = std::round(cx);
  cmd.y = baseline;
  cmd.w = -2.0f;  // centred text
  cmd.size = size;
  cmd.color = color;
  cmd.text = std::move(text);
  cmd.fontId = kFontId;
  out.push_back(std::move(cmd));
}

void addBevelBox(std::vector<DrawCommand> &out, const core::Rect &r, float b, uint32_t border, uint32_t fill,
                 uint32_t hi, uint32_t lo) {
  addRectFilled(out, r.x, r.y, r.w, r.h, border);
  const float ix = r.x + b;
  const float iy = r.y + b;
  const float iw = r.w - 2.0f * b;
  const float ih = r.h - 2.0f * b;
  if (iw <= 0.0f || ih <= 0.0f) return;
  addRectFilled(out, ix, iy, iw, ih, fill);
  // Top and left highlight bevel.
  addRectFilled(out, ix, iy, iw, b, hi);
  addRectFilled(out, ix, iy, b, ih, hi);
  // Bottom and right shadow bevel.
  addRectFilled(out, ix, iy + ih - b, iw, b, lo);
  addRectFilled(out, ix + iw - b, iy, b, ih, lo);
}

void querySurfaceSize(float &w, float &h) {
  const auto sz = pl::modmenu::getHudSurfaceSize();
  w = sz.width > 0.0f ? sz.width : 1920.0f;
  h = sz.height > 0.0f ? sz.height : 1080.0f;
}

}  // namespace

void Editor::setCallbacks(SaveCallback onSave, RedrawCallback onRedraw) {
  std::lock_guard lock(mutex_);
  onSave_ = std::move(onSave);
  onRedraw_ = std::move(onRedraw);
}

void Editor::refreshPartsLocked(bool useDpad, float sw, float sh) {
  const float dp = core::estimateDpScale(sw, sh);
  std::array<bool, core::kPartCount> vis{};
  std::array<core::Rect, core::kPartCount> van{};

  for (int i = 0; i < core::kPartCount; ++i) {
    const auto part = static_cast<core::Part>(i);
    const size_t idx = static_cast<size_t>(i);
    if (part == core::Part::Dpad) {
      if (hudkit::supported(part)) {
        if (const auto r = hudkit::vanillaRect(part); r && r->w > 0.0f && r->h > 0.0f) {
          vis[idx] = useDpad;
          van[idx] = *r;
        }
      }
      continue;
    }

    if (hudkit::supported(part)) {
      if (const auto r = hudkit::vanillaRect(part); r && r->w > 0.0f && r->h > 0.0f) {
        vis[idx] = true;
        van[idx] = *r;
      }
    }
  }

  state_.updateViewport(sw, sh, dp, vis, van);
}

void Editor::pushLivePlacement(core::Part part, const core::Placement &placement) {
  hudkit::setPlacement(part, placement);
}

void Editor::pushAllLivePlacements(const Placements &placements) {
  for (int i = 0; i < core::kPartCount; ++i) {
    const auto part = static_cast<core::Part>(i);
    hudkit::setPlacement(part, placements[static_cast<size_t>(i)]);
  }
}

bool Editor::open(const Placements &currentPlacements, bool useDpad) {
  if (!hudkit::hudVisible()) return false;

  RedrawCallback redraw;
  {
    std::lock_guard lock(mutex_);
    float sw = 1920.0f, sh = 1080.0f;
    querySurfaceSize(sw, sh);
    const float dp = core::estimateDpScale(sw, sh);

    std::array<bool, core::kPartCount> vis{};
    std::array<core::Rect, core::kPartCount> van{};
    state_.begin(sw, sh, dp, vis, van, currentPlacements);
    refreshPartsLocked(useDpad, sw, sh);
    // Re-pick default selection after populating visible parts.
    if (!state_.selected) {
      for (int i = 0; i < core::kPartCount; ++i) {
        if (state_.partVisible(static_cast<core::Part>(i))) {
          state_.selected = static_cast<core::Part>(i);
          break;
        }
      }
    }
    state_.updatePanelPlacement();
    redraw = onRedraw_;
  }
  if (redraw) redraw();
  return true;
}

bool Editor::closeSafely() {
  SaveCallback saveCb;
  RedrawCallback redrawCb;
  Placements snapshot{};
  bool closed = false;
  {
    std::lock_guard lock(mutex_);
    if (state_.closeSafely()) {
      closed = true;
      snapshot = state_.placements;
      saveCb = onSave_;
      redrawCb = onRedraw_;
    }
  }
  if (closed) {
    if (saveCb) saveCb(snapshot);
    if (redrawCb) redrawCb();
  }
  return closed;
}

bool Editor::grid() const {
  std::lock_guard lock(mutex_);
  return state_.grid;
}

void Editor::setGrid(bool on) {
  std::lock_guard lock(mutex_);
  state_.grid = on;
}

bool Editor::isOpen() const {
  std::lock_guard lock(mutex_);
  return state_.open;
}

void Editor::syncPlacements(const Placements &placements, bool useDpad) {
  RedrawCallback redrawCb;
  bool shouldRedraw = false;
  {
    std::lock_guard lock(mutex_);
    for (int i = 0; i < core::kPartCount; ++i) {
      state_.placements[static_cast<size_t>(i)] = core::sanitize(placements[static_cast<size_t>(i)]);
    }
    if (state_.open) {
      float sw = 1920.0f, sh = 1080.0f;
      querySurfaceSize(sw, sh);
      refreshPartsLocked(useDpad, sw, sh);
      shouldRedraw = true;
      redrawCb = onRedraw_;
    }
  }
  if (shouldRedraw && redrawCb) redrawCb();
}

void Editor::tick(bool useDpad) {
  if (!isOpen()) return;
  if (!hudkit::hudVisible()) {
    closeSafely();
    return;
  }
  RedrawCallback redrawCb;
  bool changed = false;
  {
    std::lock_guard lock(mutex_);
    if (!state_.open) return;
    float sw = 1920.0f, sh = 1080.0f;
    querySurfaceSize(sw, sh);
    // Not only on rotation: the D-pad and the armour or air bar can appear while the editor is open.
    if (state_.mode == core::EditorState::Mode::Idle) {
      refreshPartsLocked(useDpad, sw, sh);
      changed = true;
      redrawCb = onRedraw_;
    }
  }
  if (changed && redrawCb) redrawCb();
}

bool Editor::onTouch(const pl::input::TouchEvent &event) {
  if (!isOpen()) return false;
  if (!hudkit::hudVisible()) {
    closeSafely();
    return false;
  }

  core::EditorTouchResult res{};
  Placements snapshot{};
  SaveCallback saveCb;
  RedrawCallback redrawCb;
  {
    std::lock_guard lock(mutex_);
    if (!state_.open) return false;
    res = state_.handleTouch(event.action, event.pointerId, event.x, event.y);
    snapshot = state_.placements;
    if (res.shouldSave) saveCb = onSave_;
    if (res.dirty || res.closed) redrawCb = onRedraw_;
  }

  if (res.allChanged) {
    pushAllLivePlacements(snapshot);
  } else if (res.changedPart) {
    pushLivePlacement(*res.changedPart, snapshot[static_cast<size_t>(core::partIndex(*res.changedPart))]);
  }
  if (saveCb) saveCb(snapshot);
  if (redrawCb) redrawCb();
  return res.consumed;
}

void Editor::appendDrawCommands(std::vector<DrawCommand> &out) const {
  std::lock_guard lock(mutex_);
  if (!state_.open) return;

  const float sw = state_.screenW;
  const float sh = state_.screenH;
  const float dp = state_.dpScale;
  const float px = std::max(2.0f, std::round(dp));

  // 1. Dimmed screen backdrop.
  addRectFilled(out, 0.0f, 0.0f, sw, sh, kBackdrop);

  // 2. Grid, with the two centre lines brighter.
  if (state_.grid) {
    const float step = core::gridStep(sw, sh);
    for (int i = 0; i * step <= std::max(sw, sh) * 0.5f; ++i) {
      const uint32_t color = i == 0 ? kGridCentre : kGridLine;
      const float t = i == 0 ? 3.0f : 1.0f;
      for (const float side : {-1.0f, 1.0f}) {
        if (i * step <= sw * 0.5f) addRectFilled(out, sw * 0.5f + side * i * step - t * 0.5f, 0.0f, t, sh, color);
        if (i * step <= sh * 0.5f) addRectFilled(out, 0.0f, sh * 0.5f + side * i * step - t * 0.5f, sw, t, color);
        if (i == 0) break;
      }
    }
  }

  // 3. Boxes for each supported part (draw unselected first, selected on top).
  const float labelSize = std::clamp(12.5f * dp, 18.0f, 40.0f);
  auto drawPartBox = [&](core::Part part, bool isSel) {
    const core::Rect r = state_.rectFor(part);
    const size_t idx = static_cast<size_t>(core::partIndex(part));
    const int pct = static_cast<int>(std::lround(state_.placements[idx].scale * 100.0f));

    addRectFilled(out, r.x, r.y, r.w, r.h, isSel ? kSelFill : kBoxFill);
    const float outerT = std::max(2.0f, std::round(dp * 0.8f));
    const float innerT = std::max(2.0f, std::round(dp * (isSel ? 1.3f : 0.9f)));
    addOutline(out, r.x - outerT, r.y - outerT, r.w + 2.0f * outerT, r.h + 2.0f * outerT, outerT,
               isSel ? kSelBorderOuter : kBoxBorderOuter);
    addOutline(out, r.x, r.y, r.w, r.h, innerT, isSel ? kSelBorderInner : kBoxBorderInner);
    if (isSel && r.w > 4.0f * innerT && r.h > 4.0f * innerT) {
      addOutline(out, r.x + innerT, r.y + innerT, r.w - 2.0f * innerT, r.h - 2.0f * innerT, 1.0f, kSelRim);
    }

    // The bars sit right on top of each other: a thin one is only labelled while selected.
    std::string tag = core::kPartLabels[idx];
    if (isSel) tag += " " + std::to_string(pct) + "%";
    const float pillH = labelSize + 8.0f * dp;
    const float approxCharW = labelSize * 0.62f;
    const float pillW = std::max(44.0f * dp, static_cast<float>(tag.size()) * approxCharW + 14.0f * dp);
    const float pillX = std::clamp(r.x + (r.w - pillW) * 0.5f, 4.0f, std::max(4.0f, sw - pillW - 4.0f));
    float pillY = (r.h >= pillH + 6.0f * dp) ? (r.y + (r.h - pillH) * 0.5f) : (r.y - pillH - 4.0f * dp);
    if (!isSel && r.h < pillH + 6.0f * dp) return;
    if (pillY < 4.0f) pillY = std::min(sh - pillH - 4.0f, r.y + r.h + 4.0f * dp);

    addRectFilled(out, pillX, pillY, pillW, pillH, isSel ? kLabelSelBg : kLabelBg);
    addOutline(out, pillX, pillY, pillW, pillH, std::max(1.0f, std::round(dp * 0.6f)),
               isSel ? kSelBorderInner : kBoxBorderOuter);
    addCenteredText(out, pillX + pillW * 0.5f, pillY + pillH * 0.5f, labelSize, isSel ? kTextWhite : 0xFFE6EDF5u,
                    std::move(tag));

    // Corner resize handle on the selected box.
    if (isSel) {
      const core::Rect h = core::resizeHandleVisualRect(r, sw, sh, dp);
      const bool resizing = (state_.mode == core::EditorState::Mode::Resizing);
      addBevelBox(out, h, px, kPanelBorder, resizing ? kHandleActive : kHandleFill, kHandleHi, kHandleLo);
      // Crisp pixel grip bars inside the corner handle.
      const float g = std::max(2.0f, std::round(dp * 1.1f));
      const float rx = h.x + h.w - px * 2.0f - g;
      const float by = h.y + h.h - px * 2.0f - g;
      addRectFilled(out, rx - g * 2.0f, by, g * 3.0f, g, kPanelBorder);
      addRectFilled(out, rx, by - g * 2.0f, g, g * 3.0f, kPanelBorder);
    }
  };

  for (int i = 0; i < core::kPartCount; ++i) {
    const auto part = static_cast<core::Part>(i);
    if (!state_.partVisible(part)) continue;
    if (state_.selected && *state_.selected == part) continue;
    drawPartBox(part, false);
  }
  if (state_.selected && state_.partVisible(*state_.selected)) {
    drawPartBox(*state_.selected, true);
  }

  // 4. Compact Minecraft-style control panel (-, %, +, Reset, Reset all, Done).
  const core::PanelLayout panel = state_.panel();
  addBevelBox(out, panel.panel, px, kPanelBorder, kPanelBg, kPanelHi, kPanelLo);

  // Percentage readout inset well.
  const bool hasSel = state_.selected && state_.partVisible(*state_.selected);
  const int selPct =
      hasSel ? static_cast<int>(std::lround(state_.placements[static_cast<size_t>(core::partIndex(*state_.selected))].scale * 100.0f))
             : 100;
  addBevelBox(out, panel.readoutRect, px, kPanelBorder, kReadoutBg, kPanelLo, kPanelHi);
  const float panelTextSize = std::clamp(13.5f * dp, 20.0f, 44.0f);
  addCenteredText(out, panel.readoutRect.x + panel.readoutRect.w * 0.5f,
                  panel.readoutRect.y + panel.readoutRect.h * 0.5f, panelTextSize, kTextGold,
                  hasSel ? (std::to_string(selPct) + "%") : "--");

  for (const auto &btn : panel.buttons) {
    const bool pressed = (state_.mode == core::EditorState::Mode::PressingButton && state_.pressedButton == btn.action);
    uint32_t fill = kBtnNormal;
    uint32_t hi = kBtnNormalHi;
    uint32_t lo = kBtnNormalLo;
    if (btn.action == core::PanelAction::Done) {
      fill = pressed ? kBtnDonePressed : kBtnDone;
      hi = kBtnDoneHi;
      lo = kBtnDoneLo;
    } else if (btn.action == core::PanelAction::ResetAll) {
      fill = pressed ? kBtnDangerPressed : kBtnDanger;
      hi = kBtnDangerHi;
      lo = kBtnDangerLo;
    } else if (btn.action == core::PanelAction::Grid && state_.grid) {
      fill = kBtnDone;
      hi = kBtnDoneHi;
      lo = kBtnDoneLo;
    } else if (btn.action == core::PanelAction::ResetOne) {
      fill = pressed ? kBtnPressed : kBtnNormal;
      hi = kBtnResetHi;
      lo = kBtnNormalLo;
    } else if (pressed) {
      fill = kBtnPressed;
    }
    if (pressed) std::swap(hi, lo);

    addBevelBox(out, btn.rect, px, kPanelBorder, fill, hi, lo);
    const float btnFontSize = (btn.action == core::PanelAction::Minus || btn.action == core::PanelAction::Plus)
                                  ? std::clamp(18.0f * dp, 26.0f, 54.0f)
                                  : std::clamp(12.5f * dp, 18.0f, 38.0f);
    addCenteredText(out, btn.rect.x + btn.rect.w * 0.5f, btn.rect.y + btn.rect.h * 0.5f + (pressed ? px * 0.5f : 0.0f),
                    btnFontSize, kTextWhite,
                    btn.action == core::PanelAction::Grid && !state_.grid ? "Free" : btn.label);
  }
}

}  // namespace hudkit
