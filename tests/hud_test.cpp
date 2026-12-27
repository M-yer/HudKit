#include "hud_core.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace {

using namespace hudkit::core;

bool approx(float a, float b, float eps = 1e-2f) { return std::fabs(a - b) <= eps; }

void testPlacementAndClamping() {
  const float sw = 1920.0f, sh = 1080.0f;
  const Rect hotbar{660.0f, 980.0f, 600.0f, 80.0f};

  // Identity placement leaves rect unchanged.
  const Rect id = placed(hotbar, Placement{0.0f, 0.0f, 1.0f}, sw, sh);
  assert(approx(id.x, hotbar.x) && approx(id.y, hotbar.y) && approx(id.w, hotbar.w) && approx(id.h, hotbar.h));

  // Scale about center (2x): center stays (960, 1020) -> y would be 940..1100, clamped to 920..1080.
  const Rect scaledMid = placed(Rect{860.0f, 490.0f, 200.0f, 100.0f}, Placement{0.0f, 0.0f, 2.0f}, sw, sh);
  assert(approx(scaledMid.w, 400.0f) && approx(scaledMid.h, 200.0f));
  assert(approx(scaledMid.x + scaledMid.w * 0.5f, 960.0f));
  assert(approx(scaledMid.y + scaledMid.h * 0.5f, 540.0f));

  // Scale clamping to [0.5, 3.0] and NaN/Inf safety.
  assert(approx(clampScale(0.1f), kMinScale));
  assert(approx(clampScale(9.0f), kMaxScale));
  assert(approx(clampScale(std::numeric_limits<float>::quiet_NaN()), 1.0f));
  assert(approx(clampScale(std::numeric_limits<float>::infinity()), 1.0f));

  // Screen-edge clamping on all four edges.
  const Rect leftEdge = placed(hotbar, Placement{-1.0f, -1.0f, 1.0f}, sw, sh);
  assert(approx(leftEdge.x, 0.0f) && approx(leftEdge.y, 0.0f));
  const Rect rightEdge = placed(hotbar, Placement{1.0f, 1.0f, 1.0f}, sw, sh);
  assert(approx(rightEdge.x + rightEdge.w, sw) && approx(rightEdge.y + rightEdge.h, sh));

  // Oversized rect (wider than screen) centers safely without crashing or NaN.
  const Rect huge = placed(Rect{100.0f, 100.0f, 900.0f, 80.0f}, Placement{0.0f, 0.0f, 3.0f}, sw, sh);
  assert(std::isfinite(huge.x) && approx(huge.w, 2700.0f) && approx(huge.x + huge.w * 0.5f, sw * 0.5f));

  // Round-trip placementFromRect -> placed.
  const Rect target{250.0f, 180.0f, 900.0f, 120.0f};
  const Placement p = placementFromRect(hotbar, target, sw, sh);
  const Rect rt = placed(hotbar, p, sw, sh);
  assert(approx(rt.x, target.x, 0.5f) && approx(rt.y, target.y, 0.5f) &&
         approx(rt.w, target.w, 0.5f) && approx(rt.h, target.h, 0.5f));
}

void testSaveAndLoad() {
  auto orig = defaultPlacements();
  orig[partIndex(Part::Hearts)] = Placement{-0.125f, -0.25f, 1.5f};
  orig[partIndex(Part::Hotbar)] = Placement{0.05f, -0.02f, 0.75f};
  orig[partIndex(Part::Dpad)] = Placement{0.3f, -0.1f, 2.25f};

  const std::string encoded = save(orig);
  const auto decoded = load(encoded);
  for (int i = 0; i < kPartCount; ++i) {
    assert(approx(decoded[i].dx, orig[i].dx, 1e-4f));
    assert(approx(decoded[i].dy, orig[i].dy, 1e-4f));
    assert(approx(decoded[i].scale, orig[i].scale, 1e-4f));
  }

  // Bad / empty / garbage text -> defaults.
  for (const std::string_view bad : {"", "not valid at all", "hearts abc def ghi\n", "hearts 0 0 nan\n",
                                     "hearts 0 0 inf\n", "hearts 0 0 1 extra\n", "unknown 0.1 0.2 1.5\n"}) {
    const auto d = load(bad);
    for (int i = 0; i < kPartCount; ++i) {
      assert(approx(d[i].dx, 0.0f) && approx(d[i].dy, 0.0f) && approx(d[i].scale, 1.0f));
    }
  }

  // Partial corruption, CRLF, comments, and out-of-range clamping.
  const std::string mixed =
      "# comment\r\nv1\r\n"
      "hearts 0.2 -0.3 9.9\r\n"
      "corrupt line here\r\n"
      "xp -2.5 0.1 0.1\r\n";
  const auto parsed = load(mixed);
  assert(approx(parsed[partIndex(Part::Hearts)].dx, 0.2f));
  assert(approx(parsed[partIndex(Part::Hearts)].dy, -0.3f));
  assert(approx(parsed[partIndex(Part::Hearts)].scale, kMaxScale));
  assert(approx(parsed[partIndex(Part::Xp)].dx, -1.0f));
  assert(approx(parsed[partIndex(Part::Xp)].scale, kMinScale));
  assert(approx(parsed[partIndex(Part::Hotbar)].scale, 1.0f));
}

void testTargetsAndPanelLayout() {
  for (const auto [sw, sh] : std::array<std::pair<float, float>, 3>{{{1920.0f, 1080.0f}, {1280.0f, 720.0f}, {720.0f, 1280.0f}}}) {
    const float dp = estimateDpScale(sw, sh);
    const float minTarget = minTouchTargetPx(dp);
    assert(minTarget >= 48.0f * dp - 0.01f);

    for (const bool atBottom : {false, true}) {
      const PanelLayout p = layoutPanel(sw, sh, dp, atBottom);
      assert(p.panel.x >= 0.0f && p.panel.y >= 0.0f);
      for (const auto &btn : p.buttons) {
        assert(btn.rect.w >= minTarget - 0.01f);
        assert(btn.rect.h >= minTarget - 0.01f);
      }
    }

    // Thin XP bar expanded hit target and resize handle hit target are >= 48 dp.
    const Rect thinXp{660.0f, 940.0f, 540.0f, 16.0f};
    const Rect hitXp = expandHitRect(thinXp, minTarget);
    assert(hitXp.w >= minTarget - 0.01f && hitXp.h >= minTarget - 0.01f);
    const Rect handleHit = resizeHandleHitRect(thinXp, sw, sh, dp);
    assert(handleHit.w >= minTarget - 0.01f && handleHit.h >= minTarget - 0.01f);
  }
}

void testGrid() {
  const float step = gridStep(1920, 1200);
  assert(step == 30);
  const Rect centred = snapToGrid({905, 590, 120, 30}, 1920, 1200);  // 5 px off the centre
  assert(centred.x == 900 && centred.y == 585 && centred.w == 120 && centred.h == 30);
  const Rect next = snapToGrid({920, 590, 120, 30}, 1920, 1200);
  assert(next.x == 930);
}

void testEditorInteractions() {
  const float sw = 1920.0f, sh = 1080.0f, dp = 3.0f;
  std::array<bool, kPartCount> vis{};
  std::array<Rect, kPartCount> van{};
  vis[partIndex(Part::Hearts)] = true;
  van[partIndex(Part::Hearts)] = Rect{660.0f, 880.0f, 240.0f, 30.0f};
  vis[partIndex(Part::Hotbar)] = true;
  van[partIndex(Part::Hotbar)] = Rect{660.0f, 960.0f, 600.0f, 80.0f};

  EditorState ed;
  // Before opening, touches are NOT consumed.
  assert(!ed.handleTouch(kActionDown, 0, 700.0f, 900.0f).consumed);

  ed.begin(sw, sh, dp, vis, van, defaultPlacements());
  assert(ed.open && ed.selected == Part::Hearts);

  // Touching empty background while open STILL consumes touch.
  const auto bgDown = ed.handleTouch(kActionDown, 0, 50.0f, 500.0f);
  assert(bgDown.consumed && !bgDown.closed);
  assert(ed.handleTouch(kActionUp, 0, 50.0f, 500.0f).consumed);

  // Select Hotbar and drag it left and up; verify second finger does not disrupt drag.
  const Rect hbStart = ed.rectFor(Part::Hotbar);
  const float startX = hbStart.x + hbStart.w * 0.5f;
  const float startY = hbStart.y + hbStart.h * 0.5f;
  assert(ed.handleTouch(kActionDown, 1, startX, startY).consumed);
  assert(ed.selected == Part::Hotbar && ed.mode == EditorState::Mode::Dragging);

  // Second finger arrives and moves while pointer 1 is dragging -> consumed, drag stays pointer 1.
  assert(ed.handleTouch(kActionPointerDown, 2, 100.0f, 100.0f).consumed);
  assert(ed.handleTouch(kActionMove, 2, 400.0f, 400.0f).consumed);
  assert(ed.handleTouch(kActionPointerUp, 2, 400.0f, 400.0f).consumed);
  assert(ed.activePointer == 1);

  // Free: the part follows the finger exactly. Grid: its centre lands on a grid line.
  const auto dragMove = ed.handleTouch(kActionMove, 1, startX + 5.0f, startY - 300.0f);
  assert(dragMove.consumed && dragMove.changedPart == Part::Hotbar);
  assert(std::fabs(ed.rectFor(Part::Hotbar).x - (hbStart.x + 5.0f)) < 0.1f);
  assert(std::fabs(ed.rectFor(Part::Hotbar).y - (hbStart.y - 300.0f)) < 0.1f);
  ed.grid = true;
  ed.handleTouch(kActionMove, 1, startX + 5.0f, startY - 300.0f);
  assert(std::fabs(ed.rectFor(Part::Hotbar).x - hbStart.x) < 0.1f);
  ed.grid = false;
  assert(ed.placements[partIndex(Part::Hotbar)].dy < -0.2f);
  assert(ed.handleTouch(kActionUp, 1, startX + 5.0f, startY - 300.0f).consumed);
  assert(ed.mode == EditorState::Mode::Idle);

  // Corner handle resize grows Hotbar live and respects clamp.
  const Rect hbMoved = ed.rectFor(Part::Hotbar);
  const Rect handle = resizeHandleVisualRect(hbMoved, sw, sh, dp);
  const float hx = handle.x + handle.w * 0.5f;
  const float hy = handle.y + handle.h * 0.5f;
  assert(ed.handleTouch(kActionDown, 3, hx, hy).consumed);
  assert(ed.mode == EditorState::Mode::Resizing);
  const auto grow = ed.handleTouch(kActionMove, 3, hx + 150.0f, hy + 40.0f);
  assert(grow.consumed && grow.changedPart == Part::Hotbar);
  assert(ed.placements[partIndex(Part::Hotbar)].scale > 1.2f);
  // Dragging far past center clamps cleanly to kMinScale.
  const auto shrink = ed.handleTouch(kActionMove, 3, hbMoved.x - 500.0f, hbMoved.y - 500.0f);
  assert(shrink.consumed && approx(ed.placements[partIndex(Part::Hotbar)].scale, kMinScale));
  assert(ed.handleTouch(kActionUp, 3, hbMoved.x - 500.0f, hbMoved.y - 500.0f).consumed);

  // Panel '+' button increases scale by 10%.
  auto tapButton = [&](PanelAction target) -> EditorTouchResult {
    const PanelLayout p = ed.panel();
    for (const auto &b : p.buttons) {
      if (b.action == target) {
        const float bx = b.rect.x + b.rect.w * 0.5f;
        const float by = b.rect.y + b.rect.h * 0.5f;
        assert(ed.handleTouch(kActionDown, 4, bx, by).consumed);
        return ed.handleTouch(kActionUp, 4, bx, by);
      }
    }
    assert(false && "button not found");
    return {};
  };

  const auto plusRes = tapButton(PanelAction::Plus);
  assert(plusRes.changedPart == Part::Hotbar);
  assert(approx(ed.placements[partIndex(Part::Hotbar)].scale, 0.60f));
  const auto minusRes = tapButton(PanelAction::Minus);
  assert(minusRes.changedPart == Part::Hotbar);
  assert(approx(ed.placements[partIndex(Part::Hotbar)].scale, 0.50f));

  // Modify Hearts too, then test Reset (single) vs Reset all.
  ed.placements[partIndex(Part::Hearts)] = Placement{0.1f, -0.1f, 1.4f};
  const auto resetOne = tapButton(PanelAction::ResetOne);
  assert(resetOne.changedPart == Part::Hotbar);
  assert(approx(ed.placements[partIndex(Part::Hotbar)].scale, 1.0f));
  assert(approx(ed.placements[partIndex(Part::Hotbar)].dx, 0.0f));
  assert(approx(ed.placements[partIndex(Part::Hearts)].scale, 1.4f));  // untouched!

  const auto resetAll = tapButton(PanelAction::ResetAll);
  assert(resetAll.allChanged);
  assert(approx(ed.placements[partIndex(Part::Hearts)].scale, 1.0f));

  // Dragging off a button before releasing cancels the click.
  {
    const PanelLayout p = ed.panel();
    const Rect &doneRect = p.buttons[4].rect;
    assert(ed.handleTouch(kActionDown, 5, doneRect.x + 10.0f, doneRect.y + 10.0f).consumed);
    assert(ed.handleTouch(kActionMove, 5, 10.0f, sh - 10.0f).consumed);
    const auto upOff = ed.handleTouch(kActionUp, 5, 10.0f, sh - 10.0f);
    assert(upOff.consumed && !upOff.closed && ed.open);
  }

  // Tapping Done closes editor, signals save, and stops consuming touches!
  ed.placements[partIndex(Part::Hotbar)] = Placement{0.05f, -0.05f, 1.2f};
  const auto doneRes = tapButton(PanelAction::Done);
  assert(doneRes.consumed && doneRes.closed && doneRes.shouldSave && !ed.open);
  assert(!ed.handleTouch(kActionDown, 6, 700.0f, 900.0f).consumed);

  // Reopen, drag near top -> panel moves to bottom; closeSafely keeps edits and releases touches.
  ed.begin(sw, sh, dp, vis, van, ed.placements);
  ed.selected = Part::Hotbar;
  ed.placements[partIndex(Part::Hotbar)] = Placement{0.0f, -0.95f, 1.0f};
  ed.updatePanelPlacement();
  assert(ed.panelAtBottom);
  assert(ed.closeSafely() && !ed.open);
  assert(approx(ed.placements[partIndex(Part::Hotbar)].dy, -0.95f));
  assert(!ed.handleTouch(kActionDown, 7, 700.0f, 900.0f).consumed);
}

// Hearts are selected first and sit right above the hotbar.
void testTouchingAPartNextToTheHandlePicksThatPart() {
  EditorState editor;
  std::array<bool, kPartCount> visible{};
  std::array<Rect, kPartCount> boxes{};
  visible[partIndex(Part::Hearts)] = visible[partIndex(Part::Hotbar)] = true;
  boxes[partIndex(Part::Hearts)] = {658, 1078, 240, 28};
  boxes[partIndex(Part::Hotbar)] = {656, 1130, 606, 66};
  editor.begin(1920, 1200, 0, visible, boxes, defaultPlacements());
  assert(editor.selected == Part::Hearts);
  editor.handleTouch(0, 0, 920, 1160);
  assert(editor.selected == Part::Hotbar && editor.mode == EditorState::Mode::Dragging);
  editor.handleTouch(1, 0, 920, 1160);
  editor.handleTouch(0, 0, 700, 1090);
  editor.handleTouch(1, 0, 700, 1090);
  assert(editor.selected == Part::Hearts);
  editor.handleTouch(0, 0, 898, 1106);
  assert(editor.mode == EditorState::Mode::Resizing);
}

}  // namespace

int main() {
  testTouchingAPartNextToTheHandlePicksThatPart();
  testPlacementAndClamping();
  testSaveAndLoad();
  testTargetsAndPanelLayout();
  testGrid();
  testEditorInteractions();
  std::cout << "hud_test passed (placement, clamping, save/load, 48dp targets, grid, editor touches)\n";
  return 0;
}
