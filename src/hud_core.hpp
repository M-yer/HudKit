#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace hudkit::core {

// --- Shared interface ---

enum class Part { Hearts, Hunger, Xp, Hotbar, Armor, Air, Dpad };
inline constexpr int kPartCount = 7;

struct Rect {
  float x = 0, y = 0, w = 0, h = 0;  // screen pixels, top-left origin
};

struct Placement {
  float dx = 0, dy = 0, scale = 1;  // offset as a fraction of screen width/height; scale 0.5 .. 3
};

inline constexpr float kMinScale = 0.5f;
inline constexpr float kMaxScale = 3.0f;
inline constexpr float kScaleStep = 0.10f;

inline constexpr std::array<const char *, kPartCount> kPartKeys{
    "hearts", "hunger", "xp", "hotbar", "armor", "air", "dpad",
};

inline constexpr std::array<const char *, kPartCount> kPartLabels{
    "Hearts", "Hunger", "XP", "Hotbar", "Armor", "Air", "D-Pad",
};

inline constexpr int partIndex(Part part) noexcept { return static_cast<int>(part); }

inline constexpr bool isValidPart(Part part) noexcept {
  const int idx = partIndex(part);
  return idx >= 0 && idx < kPartCount;
}

inline std::optional<Part> partFromKey(std::string_view key) noexcept {
  for (int i = 0; i < kPartCount; ++i) {
    if (key == kPartKeys[static_cast<size_t>(i)]) return static_cast<Part>(i);
  }
  return std::nullopt;
}

inline std::array<Placement, kPartCount> defaultPlacements() noexcept {
  std::array<Placement, kPartCount> out{};
  for (auto &p : out) p = Placement{0.0f, 0.0f, 1.0f};
  return out;
}

inline float clampScale(float scale) noexcept {
  if (!std::isfinite(scale)) return 1.0f;
  return std::clamp(scale, kMinScale, kMaxScale);
}

inline Placement sanitize(const Placement &p) noexcept {
  const float dx = std::isfinite(p.dx) ? std::clamp(p.dx, -1.0f, 1.0f) : 0.0f;
  const float dy = std::isfinite(p.dy) ? std::clamp(p.dy, -1.0f, 1.0f) : 0.0f;
  return Placement{dx, dy, clampScale(p.scale)};
}

// Scales about the centre, then moves by (dx * screenW, dy * screenH), kept on screen.
inline Rect placed(const Rect &vanilla, const Placement &raw, float screenW, float screenH) noexcept {
  if (!std::isfinite(vanilla.x) || !std::isfinite(vanilla.y) || !std::isfinite(vanilla.w) ||
      !std::isfinite(vanilla.h)) {
    return {};
  }
  const float vw = std::max(0.0f, vanilla.w);
  const float vh = std::max(0.0f, vanilla.h);
  const Placement p = sanitize(raw);
  const float w = vw * p.scale;
  const float h = vh * p.scale;
  const float cx = vanilla.x + vw * 0.5f;
  const float cy = vanilla.y + vh * 0.5f;
  const float sw = (std::isfinite(screenW) && screenW > 0.0f) ? screenW : 0.0f;
  const float sh = (std::isfinite(screenH) && screenH > 0.0f) ? screenH : 0.0f;

  float x = cx - w * 0.5f + p.dx * sw;
  float y = cy - h * 0.5f + p.dy * sh;

  if (sw > 0.0f) {
    x = (w >= sw) ? (sw - w) * 0.5f : std::clamp(x, 0.0f, sw - w);
  }
  if (sh > 0.0f) {
    y = (h >= sh) ? (sh - h) * 0.5f : std::clamp(y, 0.0f, sh - h);
  }
  return Rect{x, y, w, h};
}

// Computes the Placement that maps `vanilla` to `target` (preserving scale clamp and offset range).
inline Placement placementFromRect(const Rect &vanilla, const Rect &target, float screenW, float screenH) noexcept {
  float scale = 1.0f;
  if (vanilla.w > 0.0f && std::isfinite(target.w)) {
    scale = clampScale(target.w / vanilla.w);
  } else if (vanilla.h > 0.0f && std::isfinite(target.h)) {
    scale = clampScale(target.h / vanilla.h);
  }
  const float vcx = vanilla.x + vanilla.w * 0.5f;
  const float vcy = vanilla.y + vanilla.h * 0.5f;
  const float tcx = target.x + target.w * 0.5f;
  const float tcy = target.y + target.h * 0.5f;
  const float dx = (screenW > 0.0f && std::isfinite(screenW)) ? (tcx - vcx) / screenW : 0.0f;
  const float dy = (screenH > 0.0f && std::isfinite(screenH)) ? (tcy - vcy) / screenH : 0.0f;
  return sanitize(Placement{dx, dy, scale});
}

namespace detail {

inline bool parseStrictFloat(std::string_view token, float &out) noexcept {
  if (token.empty() || token.size() > 64) return false;
  // Reject leading whitespace or hex/nan/inf text; only allow standard decimal floats.
  if (std::isspace(static_cast<unsigned char>(token.front()))) return false;
  char buf[65];
  bool sawDigit = false;
  for (size_t i = 0; i < token.size(); ++i) {
    const char c = token[i];
    if (c >= '0' && c <= '9') {
      sawDigit = true;
    } else if (c != '+' && c != '-' && c != '.' && c != 'e' && c != 'E') {
      return false;
    }
    buf[i] = c;
  }
  if (!sawDigit) return false;
  buf[token.size()] = '\0';

  // Locale-independent classic parsing via std::istringstream imbued with C locale.
  std::istringstream in(buf);
  in.imbue(std::locale::classic());
  double value = 0.0;
  in >> value;
  if (!in || !in.eof() || !std::isfinite(value)) return false;
  out = static_cast<float>(value);
  return std::isfinite(out);
}

inline std::string_view trimView(std::string_view sv) noexcept {
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
  return sv;
}

inline bool nextToken(std::string_view &line, std::string_view &token) noexcept {
  line = trimView(line);
  if (line.empty()) return false;
  size_t end = 0;
  while (end < line.size() && !std::isspace(static_cast<unsigned char>(line[end]))) ++end;
  token = line.substr(0, end);
  line.remove_prefix(end);
  return true;
}

}  // namespace detail

inline std::string save(const std::array<Placement, kPartCount> &placements) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << "v1\n";
  out << std::fixed << std::setprecision(5);
  for (int i = 0; i < kPartCount; ++i) {
    const Placement p = sanitize(placements[static_cast<size_t>(i)]);
    out << kPartKeys[static_cast<size_t>(i)] << ' ' << p.dx << ' ' << p.dy << ' ' << p.scale << '\n';
  }
  return out.str();
}

inline std::array<Placement, kPartCount> load(std::string_view text) {
  auto result = defaultPlacements();
  size_t pos = 0;
  while (pos < text.size()) {
    size_t nl = text.find('\n', pos);
    if (nl == std::string_view::npos) nl = text.size();
    std::string_view line = detail::trimView(text.substr(pos, nl - pos));
    pos = nl + 1;
    if (line.empty() || line.front() == '#' || line == "v1") continue;

    std::string_view keyTok, dxTok, dyTok, scaleTok, extraTok;
    if (!detail::nextToken(line, keyTok) || !detail::nextToken(line, dxTok) ||
        !detail::nextToken(line, dyTok) || !detail::nextToken(line, scaleTok)) {
      continue;
    }
    if (detail::nextToken(line, extraTok)) continue;  // trailing garbage

    const auto part = partFromKey(keyTok);
    if (!part) continue;

    float dx = 0.0f, dy = 0.0f, scale = 1.0f;
    if (!detail::parseStrictFloat(dxTok, dx) || !detail::parseStrictFloat(dyTok, dy) ||
        !detail::parseStrictFloat(scaleTok, scale)) {
      continue;
    }
    result[static_cast<size_t>(partIndex(*part))] = sanitize(Placement{dx, dy, scale});
  }
  return result;
}

// --- Geometry & Touch Target Helpers ---

inline constexpr float kMinTargetDp = 48.0f;
inline constexpr float kHandleVisualDp = 14.0f;

// Android MotionEvent masked actions.
inline constexpr int kActionMask = 0xFF;
inline constexpr int kActionDown = 0;
inline constexpr int kActionUp = 1;
inline constexpr int kActionMove = 2;
inline constexpr int kActionCancel = 3;
inline constexpr int kActionPointerDown = 5;
inline constexpr int kActionPointerUp = 6;

inline float estimateDpScale(float screenW, float screenH) noexcept {
  if (!std::isfinite(screenW) || !std::isfinite(screenH) || screenW <= 0.0f || screenH <= 0.0f) return 2.0f;
  return std::clamp(std::min(screenW, screenH) / 440.0f, 1.5f, 3.5f);
}

inline float minTouchTargetPx(float dpScale) noexcept {
  const float s = (std::isfinite(dpScale) && dpScale > 0.0f) ? dpScale : 2.0f;
  return kMinTargetDp * s;
}

inline bool contains(const Rect &r, float x, float y) noexcept {
  return r.w > 0.0f && r.h > 0.0f && x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

inline bool intersects(const Rect &a, const Rect &b) noexcept {
  return a.w > 0.0f && a.h > 0.0f && b.w > 0.0f && b.h > 0.0f &&
         a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

inline Rect expandHitRect(const Rect &r, float minSize) noexcept {
  const float w = std::max(r.w, minSize);
  const float h = std::max(r.h, minSize);
  const float cx = r.x + r.w * 0.5f;
  const float cy = r.y + r.h * 0.5f;
  return Rect{cx - w * 0.5f, cy - h * 0.5f, w, h};
}

inline Rect clampRectToScreen(const Rect &r, float screenW, float screenH) noexcept {
  Rect out = r;
  if (screenW > 0.0f) {
    out.x = (out.w >= screenW) ? (screenW - out.w) * 0.5f : std::clamp(out.x, 0.0f, screenW - out.w);
  }
  if (screenH > 0.0f) {
    out.y = (out.h >= screenH) ? (screenH - out.h) * 0.5f : std::clamp(out.y, 0.0f, screenH - out.h);
  }
  return out;
}

inline Rect resizeHandleVisualRect(const Rect &box, float screenW, float screenH, float dpScale) noexcept {
  const float size = kHandleVisualDp * dpScale;
  Rect r{box.x + box.w - size * 0.5f, box.y + box.h - size * 0.5f, size, size};
  return clampRectToScreen(r, screenW, screenH);
}

inline Rect resizeHandleHitRect(const Rect &box, float screenW, float screenH, float dpScale) noexcept {
  const Rect visual = resizeHandleVisualRect(box, screenW, screenH, dpScale);
  return expandHitRect(visual, minTouchTargetPx(dpScale));
}

// --- Grid (its lines start from the screen centre, so a part can always be centred) ---

inline float gridStep(float screenW, float screenH) noexcept { return std::max(8.0f, std::min(screenW, screenH) / 40.0f); }

// Puts the part's centre on the nearest grid crossing.
inline Rect snapToGrid(Rect r, float screenW, float screenH) noexcept {
  const float step = gridStep(screenW, screenH);
  const auto snap = [step](float start, float size, float screen) {
    const float fromCentre = start + size * 0.5f - screen * 0.5f;
    return screen * 0.5f + std::round(fromCentre / step) * step - size * 0.5f;
  };
  r.x = snap(r.x, r.w, screenW);
  r.y = snap(r.y, r.h, screenH);
  return r;
}

// --- Editor Panel Layout (all targets >= 48 dp) ---

enum class PanelAction { None, Minus, Plus, ResetOne, ResetAll, Done, Grid };

struct PanelButton {
  PanelAction action = PanelAction::None;
  Rect rect{};
  const char *label = "";
};

struct PanelLayout {
  Rect panel{};
  Rect readoutRect{};
  std::array<PanelButton, 6> buttons{};
  bool atBottom = false;
};

inline PanelLayout layoutPanel(float screenW, float screenH, float dpScale, bool atBottom) noexcept {
  const float dp = (std::isfinite(dpScale) && dpScale > 0.0f) ? dpScale : 2.0f;
  const float btnH = minTouchTargetPx(dp);
  const float gap = 6.0f * dp;
  const float pad = 10.0f * dp;
  const float margin = 12.0f * dp;

  const float wMinus = 48.0f * dp;
  const float wReadout = 62.0f * dp;
  const float wPlus = 48.0f * dp;
  const float wGrid = 62.0f * dp;
  const float wReset = 68.0f * dp;
  const float wResetAll = 98.0f * dp;
  const float wDone = 74.0f * dp;

  const float singleRowW = wMinus + wReadout + wPlus + wGrid + wReset + wResetAll + wDone + gap * 6.0f + pad * 2.0f;
  const bool twoRows = screenW > 0.0f && singleRowW > screenW - margin * 2.0f;

  PanelLayout out{};
  out.atBottom = atBottom;

  if (!twoRows) {
    const float pw = singleRowW;
    const float ph = btnH + pad * 2.0f;
    const float px = (screenW > 0.0f) ? std::max(0.0f, (screenW - pw) * 0.5f) : margin;
    const float py = atBottom ? std::max(0.0f, screenH - ph - margin) : margin;
    out.panel = Rect{px, py, pw, ph};

    float x = px + pad;
    const float y = py + pad;
    out.buttons[0] = {PanelAction::Minus, Rect{x, y, wMinus, btnH}, "-"};
    x += wMinus + gap;
    out.readoutRect = Rect{x, y, wReadout, btnH};
    x += wReadout + gap;
    out.buttons[1] = {PanelAction::Plus, Rect{x, y, wPlus, btnH}, "+"};
    x += wPlus + gap;
    out.buttons[5] = {PanelAction::Grid, Rect{x, y, wGrid, btnH}, "Grid"};
    x += wGrid + gap;
    out.buttons[2] = {PanelAction::ResetOne, Rect{x, y, wReset, btnH}, "Reset"};
    x += wReset + gap;
    out.buttons[3] = {PanelAction::ResetAll, Rect{x, y, wResetAll, btnH}, "Reset all"};
    x += wResetAll + gap;
    out.buttons[4] = {PanelAction::Done, Rect{x, y, wDone, btnH}, "Done"};
  } else {
    const float row1W = wMinus + wReadout + wPlus + wReset + gap * 3.0f;
    const float row2W = wGrid + wResetAll + wDone + gap * 2.0f;
    const float innerW = std::max(row1W, row2W);
    const float pw = innerW + pad * 2.0f;
    const float ph = btnH * 2.0f + gap + pad * 2.0f;
    const float px = (screenW > 0.0f) ? std::max(0.0f, (screenW - pw) * 0.5f) : margin;
    const float py = atBottom ? std::max(0.0f, screenH - ph - margin) : margin;
    out.panel = Rect{px, py, pw, ph};

    float x1 = px + (pw - row1W) * 0.5f;
    const float y1 = py + pad;
    out.buttons[0] = {PanelAction::Minus, Rect{x1, y1, wMinus, btnH}, "-"};
    x1 += wMinus + gap;
    out.readoutRect = Rect{x1, y1, wReadout, btnH};
    x1 += wReadout + gap;
    out.buttons[1] = {PanelAction::Plus, Rect{x1, y1, wPlus, btnH}, "+"};
    x1 += wPlus + gap;
    out.buttons[2] = {PanelAction::ResetOne, Rect{x1, y1, wReset, btnH}, "Reset"};

    float x2 = px + (pw - row2W) * 0.5f;
    const float y2 = y1 + btnH + gap;
    out.buttons[5] = {PanelAction::Grid, Rect{x2, y2, wGrid, btnH}, "Grid"};
    x2 += wGrid + gap;
    out.buttons[3] = {PanelAction::ResetAll, Rect{x2, y2, wResetAll, btnH}, "Reset all"};
    x2 += wResetAll + gap;
    out.buttons[4] = {PanelAction::Done, Rect{x2, y2, wDone, btnH}, "Done"};
  }
  return out;
}

// --- Pure Editor State Machine ---

struct EditorTouchResult {
  bool consumed = false;
  bool dirty = false;
  bool closed = false;
  bool shouldSave = false;
  std::optional<Part> changedPart;
  bool allChanged = false;
};

struct EditorState {
  enum class Mode { Idle, Dragging, Resizing, PressingButton };

  bool open = false;
  float screenW = 1920.0f;
  float screenH = 1080.0f;
  float dpScale = 3.0f;
  std::array<bool, kPartCount> visible{};
  std::array<Rect, kPartCount> vanilla{};
  std::array<Placement, kPartCount> placements = defaultPlacements();
  std::optional<Part> selected;
  bool panelAtBottom = false;

  Mode mode = Mode::Idle;
  int activePointer = -1;
  PanelAction pressedButton = PanelAction::None;
  float startTouchX = 0.0f;
  float startTouchY = 0.0f;
  Rect startRect{};
  float startScale = 1.0f;
  bool grid = false;  // off = parts go exactly where they are dragged; kept when the editor is opened again

  void begin(float sw, float sh, float dp, const std::array<bool, kPartCount> &vis,
             const std::array<Rect, kPartCount> &van, const std::array<Placement, kPartCount> &initial) {
    screenW = (sw > 0.0f) ? sw : 1920.0f;
    screenH = (sh > 0.0f) ? sh : 1080.0f;
    dpScale = (dp > 0.0f) ? dp : estimateDpScale(screenW, screenH);
    visible = vis;
    vanilla = van;
    for (int i = 0; i < kPartCount; ++i) {
      placements[static_cast<size_t>(i)] = sanitize(initial[static_cast<size_t>(i)]);
    }
    selected = std::nullopt;
    for (int i = 0; i < kPartCount; ++i) {
      if (visible[static_cast<size_t>(i)] && vanilla[static_cast<size_t>(i)].w > 0.0f &&
          vanilla[static_cast<size_t>(i)].h > 0.0f) {
        selected = static_cast<Part>(i);
        break;
      }
    }
    open = true;
    mode = Mode::Idle;
    activePointer = -1;
    pressedButton = PanelAction::None;
    updatePanelPlacement();
  }

  void updateViewport(float sw, float sh, float dp, const std::array<bool, kPartCount> &vis,
                      const std::array<Rect, kPartCount> &van) {
    if (sw > 0.0f) screenW = sw;
    if (sh > 0.0f) screenH = sh;
    if (dp > 0.0f) dpScale = dp;
    visible = vis;
    vanilla = van;
    if (selected && !partVisible(*selected)) {
      selected = std::nullopt;
      for (int i = 0; i < kPartCount; ++i) {
        if (partVisible(static_cast<Part>(i))) {
          selected = static_cast<Part>(i);
          break;
        }
      }
    }
    if (mode == Mode::Idle) updatePanelPlacement();
  }

  bool closeSafely() {
    if (!open) return false;
    open = false;
    mode = Mode::Idle;
    activePointer = -1;
    pressedButton = PanelAction::None;
    return true;
  }

  bool partVisible(Part part) const noexcept {
    if (!isValidPart(part)) return false;
    const size_t i = static_cast<size_t>(partIndex(part));
    return visible[i] && vanilla[i].w > 0.0f && vanilla[i].h > 0.0f;
  }

  Rect rectFor(Part part) const noexcept {
    if (!isValidPart(part)) return {};
    const size_t i = static_cast<size_t>(partIndex(part));
    return placed(vanilla[i], placements[i], screenW, screenH);
  }

  PanelLayout panel() const noexcept { return layoutPanel(screenW, screenH, dpScale, panelAtBottom); }

  void updatePanelPlacement() noexcept {
    if (!selected || !partVisible(*selected)) {
      panelAtBottom = false;
      return;
    }
    const Rect sel = rectFor(*selected);
    const PanelLayout top = layoutPanel(screenW, screenH, dpScale, false);
    const PanelLayout bot = layoutPanel(screenW, screenH, dpScale, true);
    if (intersects(sel, top.panel) && !intersects(sel, bot.panel)) {
      panelAtBottom = true;
    } else if (!intersects(sel, top.panel)) {
      panelAtBottom = false;
    }
  }

  bool onAnyPart(float x, float y) const noexcept {
    for (int i = 0; i < kPartCount; ++i)
      if (partVisible(static_cast<Part>(i)) && contains(rectFor(static_cast<Part>(i)), x, y)) return true;
    return false;
  }

  std::optional<Part> hitTestPart(float x, float y) const noexcept {
    const float minTarget = minTouchTargetPx(dpScale);
    std::optional<Part> best;
    bool bestExact = false;
    float bestArea = 1e30f;
    float bestDist2 = 1e30f;

    for (int i = 0; i < kPartCount; ++i) {
      const Part part = static_cast<Part>(i);
      if (!partVisible(part)) continue;
      const Rect r = rectFor(part);
      const Rect hit = expandHitRect(r, minTarget);
      if (!contains(hit, x, y)) continue;
      const bool exact = contains(r, x, y);
      const float area = r.w * r.h;
      const float cx = r.x + r.w * 0.5f;
      const float cy = r.y + r.h * 0.5f;
      const float dist2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
      if (!best || (exact && !bestExact) ||
          (exact == bestExact && (area < bestArea - 1.0f || (std::fabs(area - bestArea) <= 1.0f && dist2 < bestDist2)))) {
        best = part;
        bestExact = exact;
        bestArea = area;
        bestDist2 = dist2;
      }
    }
    return best;
  }

  PanelAction hitTestPanelButton(float x, float y) const noexcept {
    const PanelLayout p = panel();
    for (const auto &btn : p.buttons) {
      if (contains(btn.rect, x, y)) return btn.action;
    }
    return PanelAction::None;
  }

  EditorTouchResult handleTouch(int action, int pointerId, float x, float y) {
    EditorTouchResult res{};
    if (!open) return res;
    res.consumed = true;

    const int masked = action & kActionMask;

    if (masked == kActionCancel) {
      if (mode != Mode::Idle) {
        mode = Mode::Idle;
        activePointer = -1;
        pressedButton = PanelAction::None;
        res.dirty = true;
      }
      return res;
    }

    if (masked == kActionDown || masked == kActionPointerDown) {
      if (activePointer != -1) return res;  // consume extra fingers without interrupting current gesture

      const PanelLayout p = panel();
      if (contains(p.panel, x, y)) {
        const PanelAction btn = hitTestPanelButton(x, y);
        if (btn != PanelAction::None) {
          mode = Mode::PressingButton;
          activePointer = pointerId;
          pressedButton = btn;
          res.dirty = true;
        }
        return res;
      }

      if (selected && partVisible(*selected)) {
        const Rect selRect = rectFor(*selected);
        // The finger-sized area around the handle reaches over neighbouring parts: touching a part itself picks that part.
        if (contains(resizeHandleVisualRect(selRect, screenW, screenH, dpScale), x, y) ||
            (contains(resizeHandleHitRect(selRect, screenW, screenH, dpScale), x, y) && !onAnyPart(x, y))) {
          mode = Mode::Resizing;
          activePointer = pointerId;
          startTouchX = x;
          startTouchY = y;
          startRect = selRect;
          startScale = placements[static_cast<size_t>(partIndex(*selected))].scale;
          res.dirty = true;
          return res;
        }
      }

      if (const auto hit = hitTestPart(x, y)) {
        selected = *hit;
        mode = Mode::Dragging;
        activePointer = pointerId;
        startTouchX = x;
        startTouchY = y;
        startRect = rectFor(*hit);
        res.dirty = true;
      }
      return res;
    }

    if (masked == kActionMove) {
      if (pointerId != activePointer) return res;

      if (mode == Mode::PressingButton) {
        const PanelAction over = hitTestPanelButton(x, y);
        if (over != pressedButton) {
          pressedButton = PanelAction::None;
          res.dirty = true;
        }
        return res;
      }

      if (mode == Mode::Dragging && selected && partVisible(*selected)) {
        Rect moved = startRect;
        moved.x += (x - startTouchX);
        moved.y += (y - startTouchY);
        if (grid) moved = snapToGrid(moved, screenW, screenH);
        const size_t idx = static_cast<size_t>(partIndex(*selected));
        placements[idx] = placementFromRect(vanilla[idx], moved, screenW, screenH);
        res.changedPart = *selected;
        res.dirty = true;
        return res;
      }

      if (mode == Mode::Resizing && selected && partVisible(*selected)) {
        const float cx = startRect.x + startRect.w * 0.5f;
        const float cy = startRect.y + startRect.h * 0.5f;
        const float diag = std::hypot(startRect.w, startRect.h);
        const float nx = (diag > 1e-3f) ? (startRect.w / diag) : 0.70710678f;
        const float ny = (diag > 1e-3f) ? (startRect.h / diag) : 0.70710678f;
        float startProj = (startTouchX - cx) * nx + (startTouchY - cy) * ny;
        if (startProj < 16.0f) startProj = std::max(16.0f, diag * 0.5f);
        const float curProj = (x - cx) * nx + (y - cy) * ny;
        const float ratio = curProj / startProj;
        const float rawScale = startScale * ratio;
        const float rounded = std::round(rawScale * 100.0f) / 100.0f;
        const size_t idx = static_cast<size_t>(partIndex(*selected));
        placements[idx].scale = clampScale(rounded);
        res.changedPart = *selected;
        res.dirty = true;
        return res;
      }
      return res;
    }

    if (masked == kActionUp || masked == kActionPointerUp) {
      if (pointerId != activePointer) return res;

      const Mode prevMode = mode;
      const PanelAction actionToRun =
          (prevMode == Mode::PressingButton && hitTestPanelButton(x, y) == pressedButton) ? pressedButton
                                                                                          : PanelAction::None;
      mode = Mode::Idle;
      activePointer = -1;
      pressedButton = PanelAction::None;
      res.dirty = true;

      if (actionToRun != PanelAction::None) {
        applyPanelAction(actionToRun, res);
      } else if (prevMode == Mode::Dragging || prevMode == Mode::Resizing) {
        updatePanelPlacement();
      }
      return res;
    }

    return res;
  }

  void applyPanelAction(PanelAction act, EditorTouchResult &res) {
    switch (act) {
      case PanelAction::Minus:
      case PanelAction::Plus: {
        if (!selected || !partVisible(*selected)) return;
        const size_t idx = static_cast<size_t>(partIndex(*selected));
        const float delta = (act == PanelAction::Plus) ? kScaleStep : -kScaleStep;
        const float stepped = std::round((placements[idx].scale + delta) * 20.0f) / 20.0f;
        placements[idx].scale = clampScale(stepped);
        res.changedPart = *selected;
        res.dirty = true;
        updatePanelPlacement();
        return;
      }
      case PanelAction::ResetOne: {
        if (!selected || !partVisible(*selected)) return;
        const size_t idx = static_cast<size_t>(partIndex(*selected));
        placements[idx] = Placement{0.0f, 0.0f, 1.0f};
        res.changedPart = *selected;
        res.dirty = true;
        updatePanelPlacement();
        return;
      }
      case PanelAction::ResetAll: {
        placements = defaultPlacements();
        res.allChanged = true;
        res.dirty = true;
        updatePanelPlacement();
        return;
      }
      case PanelAction::Grid:
        grid = !grid;
        res.dirty = true;
        return;
      case PanelAction::Done: {
        open = false;
        res.closed = true;
        res.shouldSave = true;
        res.dirty = true;
        return;
      }
      case PanelAction::None:
        return;
    }
  }
};

}  // namespace hudkit::core
