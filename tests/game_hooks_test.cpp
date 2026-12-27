#include <functional>
#include "hud_hooks.cpp"
// A test double for the shared interface, used only in the game-only worktree.
#ifdef HUDKIT_TEST_CORE
namespace hudkit::core {
Rect placed(const Rect &r, const Placement &p, float w, float h) {
  float a = r.w * p.scale, b = r.h * p.scale;
  return {std::clamp(r.x + (r.w - a) / 2 + w * p.dx, 0.f, std::max(0.f, w - a)),
          std::clamp(r.y + (r.h - b) / 2 + h * p.dy, 0.f, std::max(0.f, h - b)), a, b};
}
} // namespace hudkit::core
#endif
#include <cassert>
#include <iostream>
namespace pl::modmenu {
HudSurfaceSize getHudSurfaceSize() { return {1600, 800}; }
} // namespace pl::modmenu
namespace pl::memory {
bool unhook(void *, void *) { return true; }
} // namespace pl::memory
namespace hudkit {
struct Obj {
  std::array<unsigned char, 512> data{};
  Obj() { write(this, 0x18, uint16_t(17)); }
  void set(Rect a) { write(this, 0x38, Geometry{{a.x, a.y}, {a.w, a.h}}); }
  void children(std::vector<Root> &kids) {
    write(this, 0x90, Range{uintptr_t(kids.data()), uintptr_t(kids.data() + kids.size())});
  }
  void label(std::string_view s) {
    assert(s.size() <= 22);
    data[0x20] = 2 * s.size();
    memcpy(data.data() + 0x21, s.data(), s.size());
  }
  void attach(Obj &component, uintptr_t vtable) {
    write(this, 0xb0, Range{uintptr_t(&componentPtr), uintptr_t(&componentPtr) + 8});
    componentPtr = &component;
    write(&component, 0, vtable);
    write(&component, 8, this);
  }
  void init(Obj &component, Obj &r, uintptr_t vtable) {
    attach(component, tables.custom);
    write(&component, 0x20, &r);
    write(&r, 0, vtable);
  }
  Obj *componentPtr{};
};
static Area area{440, 1160, 712, 800};
static int selected = -1;
static int popCount{};
static float mat[16];
// Runs while the tree is being drawn, after the layout inside the draw call.
static std::function<void()> whileDrawn;
void frame(void *tree) {
  onRender(tree, nullptr);
  assert(!drawing && changes.empty() && texts.empty() && hotbarIcons.empty());
}

struct alignas(8) Contact {
  int id, phase;
  Vec pos;
  uint8_t stick = 0, excluded = 0;
  int available = 1;
};
static_assert(sizeof(Contact) == 0x18 && offsetof(Contact, excluded) == 0x11);

void testButtons() {
  struct Edges {
    int calls = 0, down = 0, up = 0;
  } edges;
  // Model the native hit test, owner fallback and edge emission. The detour
  // must leave coordinates, availability and all other contacts alone.
  touchButton.original = +[](void *b, void *events, void *input, int direction) {
    assert(direction == -1);
    auto &e = *static_cast<Edges *>(events);
    ++e.calls;
    const auto list = read<Range>(input, 0);
    const int old = read<int>(b, 0x100);
    int next = -1;
    for (auto addr = list.begin; addr < list.end; addr += sizeof(Contact)) {
      auto &p = *reinterpret_cast<Contact *>(addr);
      if (old != -1 && old != p.id) continue;
      if (!p.stick && p.pos.x < 100 && p.available) {
        if (!read<uint8_t>(b, 0x104)) p.available = 0;
        if (read<int>(b, 0x108) == 4 && !read<uint8_t>(b, 0x118)) {
          write(b, 0x118, uint8_t{1});
          break;
        }
        next = p.id;
        break;
      }
      if (old == p.id && read<uint8_t>(b, 0x119)) next = old;
    }
    if (next != old) {
      if (next == -1) ++e.up;
      else ++e.down;
      write(b, 0x100, next);
    }
  };
  Obj b;
  write(&b, 0x100, -1);
  auto dispatch = [&](std::vector<Contact> &points) {
    const auto begin = uintptr_t(points.data());
    Range input{begin, begin + points.size() * sizeof(Contact)};
    onTouchButton(&b, &edges, &input, -1);
    return read<int>(&b, 0x100);
  };
  auto look = [](const std::vector<Contact> &points) {
    for (auto &p : points)
      if (p.available && !p.excluded) return p.id;
    return -1;
  };
  for (auto id : {0xf2d28308u, 0x8a5001fcu, 0x90aee275u, 0x8f6d9d9fu, 0xacbb626cu,
                  0xf66961afu, 0xfdd2096du, 0xb74c2c98u, 0xeef7309du, 0xe9c1ffaeu}) {
    edges = {};
    const uint8_t shared = id == 0xf2d28308u || id == 0x8a5001fcu;
    write(&b, 0xc0, id);
    write(&b, 0x104, shared);
    write(&b, 0x119, shared);
    setButtonsStill(true);
    std::vector<Contact> points{{7, 0, {42, 90}}, {0, 1, {10, 20}, 1, 0, 0}, {3, 0, {600, 500}}};
    assert(dispatch(points) == 7 && points[0].excluded && look(points) == 3);
    assert(points[0].available == shared && points[0].pos.x == 42);
    assert(points[1].stick && !points[1].excluded && points[1].pos.y == 20);
    // One MOVE, reordered contacts, owner far outside, other finger still looking.
    std::swap(points[0], points[1]);
    points[1].pos = {800, 720};
    points[1].available = 1;
    points[1].phase = points[2].phase = 1;
    points[2].pos = {640, 560};
    assert(dispatch(points) == 7 && look(points) == 3);
    assert(points[1].pos.y == 720 && points[2].pos.x == 640 && read<uint8_t>(&b, 0x119) == shared);
    points.pop_back();
    assert(dispatch(points) == 7 && look(points) == -1);
    points.pop_back();
    assert(dispatch(points) == -1 && edges.down == 1 && edges.up == 1 && edges.calls == 4);
    points.push_back({7, 0, {400, 90}});
    assert(dispatch(points) == -1 && look(points) == 7);
  }
  write(&b, 0x104, uint8_t{1});
  for (auto id : {binding("button.jump"), binding("button.up"), binding("button.pause")}) {
    write(&b, 0xc0, id);
    setButtonsStill(id != binding("button.jump"));
    std::vector<Contact> points{{0, 0, {20, 50}}};
    assert(dispatch(points) == 0 && look(points) == 0);
    points.clear();
    assert(dispatch(points) == -1);
  }
  // A look finger sliding into a button did not start on that button.
  write(&b, 0xc0, binding("button.jump"));
  std::vector<Contact> slide{{2, 1, {20, 30}}};
  assert(dispatch(slide) == 2 && look(slide) == 2);
  slide[0].pos.x = 200;
  assert(dispatch(slide) == -1 && look(slide) == 2);

  // The first tap arms D-pad sneak without emitting a press. Ignore another
  // control's already-consumed DOWN in the same vector.
  write(&b, 0xc0, binding("button.sneak_toggle"));
  write(&b, 0x104, uint8_t{0});
  write(&b, 0x108, 4);
  std::vector<Contact> taps{{0, 0, {15, 20}, 1, 0, 0}, {1, 0, {25, 20}}, {2, 0, {300, 20}}};
  edges = {};
  assert(dispatch(taps) == -1 && !taps[0].excluded && taps[1].excluded && look(taps) == 2);
  taps[1].pos.x = 400;
  taps[1].phase = taps[1].available = 1;
  assert(dispatch(taps) == -1 && look(taps) == 2 && !edges.down);
  taps = {{4, 0, {25, 20}}};
  assert(dispatch(taps) == 4 && taps[0].excluded && edges.down == 1);
  taps.clear();
  assert(dispatch(taps) == -1 && edges.up == 1);
}

void test() {
  render.original = +[](void *t, void *) {
    onLayout(t, 1, 0);
    onLayout(t, 0, 1);
    if (whileDrawn) whileDrawn();
  };
  tables = newBuild;
  layout.original = +[](void *, int, int) {};
  bounds.original = +[](void *, const Area *) { return area; };
  tap.original = +[](void *p) {
    auto x = read<int16_t>(p, 0x82), y = read<int16_t>(p, 0x84);
    selected = x >= 440 && x < 1160 && y >= 712 && y < 800 ? (x - 440) / 80 : -1;
    return selected >= 0;
  };
  hit.original = tap.original.load();
  pad.original = +[](void *gui) {
    onSafe(gui);
    return Area{40, 280, 440, 680};
  };
  safe.original = +[](void *) { return Area{0, 1600, 0, 800}; };
  mode.original = +[](void *) { return 1; };
  Obj tree, manager, rootNode, hearts, hotbar, xp, lvl, hc, hr, bc, br, gui;
  Obj ctx, sc, camera;
  write(&tree, 0x18, Vec{400, 200});
  write(&tree, 0x50, &manager);
  write(&manager, 8, Root{&rootNode, &manager});
  write(&ctx, 0x10, &sc);
  write(&sc, 0x18, &camera);
  rootNode.set({0, 0, 400, 200});
  hearts.set({12, 12, 80, 10});
  hearts.init(hc, hr, tables.hearts);
  hotbar.set({110, 178, 180, 22});
  hotbar.init(bc, br, tables.slots);
  xp.set({110, 162, 180, 4});
  Obj sprite, label, offhand, cd, cdRenderer;
  offhand.set({0, 100, 20, 20});
  offhand.init(cd, cdRenderer, tables.cooldown);
  write(&cdRenderer, 0xc, 1);
  xp.attach(sprite, tables.sprite);
  const char *path = "textures/ui/experiencebarempty";
  write(&sprite, 0x28, uint8_t(33));
  write(&sprite, 0x30, strlen(path));
  write(&sprite, 0x38, path);
  lvl.attach(label, tables.label);
  write(&label, 0x13c, 1.25f);
  lvl.set({84, -10, 12, 10});
  lvl.label("exp_text");
  std::vector<Root> kids{{&hearts, &hc}, {&hotbar, &bc}, {&xp, &xp}, {&offhand, &cd}};
  std::vector<Root> labels{{&lvl, &lvl}};
  rootNode.children(kids);
  xp.children(labels);
  assert(!isInstalled());
  live = true;
  barReady = true;
  padReady = true;
  frame(&tree);
  assert(hudVisible() && supported(Part::Hearts) && supported(Part::Hotbar));
  assert(!supported(Part::Armor) && !supported(Part::Dpad));
  assert(vanillaRect(Part::Xp)->h == 56);
  setPlacement(Part::Hotbar, {0, -.4f, 1.5f});
  setPlacement(Part::Hearts, {.25f, .2f, 2});
  setPlacement(Part::Xp, {0, -.1f, 1.5f});
  const auto vanillaHotbar = read<Geometry>(&hotbar, 0x38), vanillaLevel = read<Geometry>(&lvl, 0x38),
             vanillaHearts = read<Geometry>(&hearts, 0x38);
  const auto same = [](const Geometry &x, const Geometry &y) { return !std::memcmp(&x, &y, sizeof x); };
  int drawnFrames = 0;
  whileDrawn = [&] {
    ++drawnFrames;
    assert(vanillaRect(Part::Hotbar)->x == 440);
    assert(read<Vec>(&hotbar, 0x40).x == 270);
    assert(read<Vec>(&lvl, 0x38).x == 126);
    // The stored font never changes; the text is only larger while the game draws it.
    static float drawn;
    text.original = [](void *l, void *) { drawn = read<float>(l, 0x13c); };
    const auto box = read<Geometry>(&lvl, 0x38);
    onText(&label, nullptr);
    assert(drawn == 1.875f && read<float>(&label, 0x13c) == 1.25f && same(read<Geometry>(&lvl, 0x38), box));
    assert(read<Vec>(&offhand, 0x38).x == 0);
    assert(read<Vec>(&hearts, 0x40).x == 160);
  };
  for (int i = 0; i < 120; i++) {
    frame(&tree);
    // Between frames the game must only ever see the vanilla places, also when it lays out again.
    onLayout(&tree, i % 2, 1 - i % 2);
    assert(same(read<Geometry>(&hotbar, 0x38), vanillaHotbar) && same(read<Geometry>(&lvl, 0x38), vanillaLevel));
    assert(same(read<Geometry>(&hearts, 0x38), vanillaHearts));
  }
  assert(drawnFrames == 120);
  whileDrawn = nullptr;
  // Fingers: all nine slots at the new place, the old place, a drag, and a menu on top.
  static short fx, fy;
  feed.original = +[](char, char, short x, short y, int) { fx = x; fy = y; };
  const auto was = *vanillaRect(Part::Hotbar);
  const auto t = state.active[index(Part::Hotbar)];
  for (int slot = 0; slot < 9; ++slot) {
    const Vec want{was.x + was.w * (slot + .5f) / 9, was.y + was.h / 2}, at = t.apply(want);
    onFeed(1, 1, short(at.x), short(at.y), slot);
    assert(std::abs(fx - want.x) < 2 && std::abs(fy - want.y) < 2);
    const short bx = fx, by = fy;
    onFeed(0, 0, short(at.x + 30), short(at.y - 10), slot);
    assert(std::abs(fx - bx - 30) < 2 && std::abs(fy - by + 10) < 2);
    onFeed(1, 0, short(at.x), short(at.y), slot);
    assert(fx == bx && fy == by);
    onFeed(1, 1, 5, 5, slot);
    assert(fx == 5 && fy == 5);
  }
  onFeed(1, 1, short(was.x + 10), short(was.y + 10), 0);
  assert(fx == short(was.x + 10) && fy < was.y);
  covered = true;
  onFeed(1, 1, short(was.x + 10), short(was.y + 10), 0);
  assert(fy == short(was.y + 10));
  covered = false;
  write(&gui, 0x40, Vec{1600, 800});
  auto a = onBounds(&gui, &area);
  assert(a.left == 260 && a.right == 1340);
  for (int slot = 0; slot < 9; ++slot) {
    int16_t x = a.left + 60 + 120 * slot, y = (a.top + a.bottom) / 2;
    write(&gui, 0x82, x);
    write(&gui, 0x84, y);
    assert(onHit(&gui) && onTap(&gui) && selected == slot);
    assert(read<int16_t>(&gui, 0x82) == x && read<int16_t>(&gui, 0x84) == y);
  }
  write(&gui, 0x84, int16_t(750));
  assert(!onHit(&gui));
  pushMatrix = +[](void *, bool) {
    mat[0] = mat[5] = mat[10] = mat[15] = 1;
    return MatrixFrame{nullptr, mat};
  };
  popMatrix = +[](MatrixFrame *) { ++popCount; };
  draw.original = +[](void *component, void *, void *, int) {
    Vec p = read<Vec>(read<void *>(component, 8), 0x10);
    assert(mat[0] == 2 && mat[5] == 2 && mat[12] == -p.x && mat[13] == -p.y);
  };
  onDraw(&hc, &ctx, nullptr, 0);
  assert(popCount == 1);
  write(&gui, 0x48, Vec{1600, 800});
  setDpad(true);
  setPlacement(Part::Dpad, {.25f, 0, 1.5f});
  assert(onMode(nullptr) == 2);
  auto box = onPad(&gui);
  assert(box.left == 380 && box.right == 740 && supported(Part::Dpad));
  setDpad(false);
  assert(onMode(nullptr) == 1 && onPad(&gui).left == 40 && !supported(Part::Dpad));
  for (int i = 0; i < core::kPartCount; i++)
    setPlacement(Part(i), {});
  frame(&tree);
  assert(read<Vec>(&hearts, 0x38).x == 12 && read<Vec>(&hotbar, 0x40).x == 180);
  assert(read<Vec>(&lvl, 0x38).x == 84);
  assert(read<float>(&label, 0x13c) == 1.25f);
  assert(read<Vec>(&hotbar, 0x10).x == 110);
  setPlacement(Part::Hearts, {.2f, 0, .5f});
  frame(&tree);
  hearts.set({6, 8, 70, 6});
  setPlacement(Part::Hearts, {});
  frame(&tree);
  assert(vanillaRect(Part::Hearts)->x == 24 && vanillaRect(Part::Hearts)->w == 280);
  state.seen = {};
  assert(!hudVisible() && !supported(Part::Hearts));
  testButtons();
  uninstall();
  assert(!buttonsStill);
  std::cout << "synthetic layout, matrix, slots, D-pad, reset, expiry and touch buttons passed\n";
}
} // namespace hudkit
int main() { hudkit::test(); }
