#include "hud_hooks.hpp"
#include "game.hpp"
#include "mod_support.hpp"

#include <pl/Logger.hpp>
#include <pl/ModMenu.hpp>
#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <mutex>
#include <vector>

namespace hudkit {
namespace {
using namespace game;
using core::Part;
using core::Placement;
using core::Rect;
using Clock = std::chrono::steady_clock;
constexpr int index(Part p) { return static_cast<int>(p); }
template <class T> using Parts = std::array<T, core::kPartCount>;
using Boxes = Parts<std::optional<Rect>>;

struct Transform {
  float scale = 1, x = 0, y = 0;
  bool idle() const { return scale == 1 && x == 0 && y == 0; }
  Vec apply(Vec v) const { return {v.x * scale + x, v.y * scale + y}; }
  Area apply(Area a) const {
    return {a.left * scale + x, a.right * scale + x, a.top * scale + y, a.bottom * scale + y};
  }
};
Transform transform(Rect r, Placement p, float w, float h) {
  if (p.dx == 0 && p.dy == 0 && p.scale == 1) return {};
  const auto dest = core::placed(r, p, w, h);
  return {p.scale, dest.x - r.x * p.scale, dest.y - r.y * p.scale};
}

struct State {
  Parts<Placement> settings{};
  Boxes vanilla{};
  Parts<Transform> active{};
  Clock::time_point seen{};
  bool fresh() const { return Clock::now() - seen < std::chrono::milliseconds(450); }
};
State state;
std::mutex lockState;
std::atomic_bool live{}, usePad{}, buttonsStill{};
bool barReady{}, padReady{};
Tables tables{};
uintptr_t base{};
std::future<void> installer;
#ifdef HUDKIT_DEBUG
pl::log::Logger *debugLog{};
#endif

// PROVEN — LeviLauncher can update each original on later hook-chain changes.
template <class F> struct Hook {
  std::atomic<F> original{};
  pl::memory::HookHandle handle;
  bool attach(uintptr_t addr, F detour) {
    if (!addr) return false;
    handle = {reinterpret_cast<void *>(addr), reinterpret_cast<void *>(detour),
              reinterpret_cast<void **>(&original)};
    return handle.installed();
  }
};
Hook<LayoutFn> layout;
Hook<TextFn> render;
Hook<DrawFn> draw;
Hook<TextFn> text;
Hook<BarFn> bounds;
Hook<CheckFn> hit, tap;
Hook<ModeFn> mode;
Hook<AreaFn> pad, safe;
Hook<ButtonFn> touchButton;
Hook<FeedFn> feed;

template <class T> T read(const void *object, size_t off) {
  T result;
  std::memcpy(&result, static_cast<const char *>(object) + off, sizeof result);
  return result;
}
template <class T> void write(void *object, size_t off, const T &value) {
  std::memcpy(static_cast<char *>(object) + off, &value, sizeof value);
}
bool valid(Vec v) { return std::isfinite(v.x) && std::isfinite(v.y); }
bool screen(Vec v) { return valid(v) && v.x >= 64 && v.y >= 64 && v.x <= 32768 && v.y <= 32768; }
struct Range {
  uintptr_t begin, end;
  size_t count(size_t stride, size_t max) const {
    const auto n = end - begin;
    return begin && !(begin % 8) && !(n % stride) && n / stride <= max ? n / stride : 0;
  }
  void *at(size_t offset) const { return read<void *>(reinterpret_cast<void *>(begin), offset); }
};
std::optional<Part> renderer(uintptr_t vt) {
  if (vt == tables.hearts) return Part::Hearts;
  if (vt == tables.hunger) return Part::Hunger;
  if (vt == tables.armor) return Part::Armor;
  if (vt == tables.air) return Part::Air;
  if (vt == tables.bar || vt == tables.slots || vt == tables.cooldown) return Part::Hotbar;
  return {};
}
void *componentOf(void *control, uintptr_t table) {
  const auto list = read<Range>(control, 0xb0);
  const size_t n = list.count(8, 64);
  for (size_t i = 0; i < n; ++i) {
    auto *c = list.at(8 * i);
    if (c && read<uintptr_t>(c, 0) == base + table) return c;
  }
  return nullptr;
}
uintptr_t custom(void *control) {
  auto *c = componentOf(control, tables.custom);
  auto *r = c ? read<void *>(c, 0x20) : nullptr;
  if (!r) return 0;
  const auto vt = read<uintptr_t>(r, 0) - base;
  // The offhand uses the same renderer with kind 1 (8dea574).
  return vt == tables.cooldown && read<int>(r, 0xc) != 0 ? 0 : vt;
}

// Borrow the game's libc++ string. Never construct or destroy it with our allocator.
std::string_view gameString(void *control, size_t offset) {
  const auto tag = read<uint8_t>(control, offset);
  const size_t n = tag & 1 ? read<size_t>(control, offset + 8) : tag >> 1;
  if (!n || n > 128 || (!(tag & 1) && n > 22)) return {};
  const char *s =
      tag & 1 ? read<const char *>(control, offset + 16) : static_cast<char *>(control) + offset + 1;
  if (!s) return {};
  return {s, n};
}
// GUESS — pack-specific JSON IDs. Only use them in a tree with a proven HUD renderer.
std::optional<Part> named(void *control) {
  auto key = gameString(control, 0x20);
  key = key.substr(0, key.find('@'));
  if (key == "hotbar" || key == "hotbar_panel" || key == "hotbar_grid" || key == "hotbar_base_image" ||
      key == "hotbar_slot" || key == "hotbar_selection" || key == "hotbar_items" || key == "hotbar_button")
    return Part::Hotbar;
  if (key == "exp_bar" || key == "exp_bar_and_horse_jump_bar" || key == "exp_bar_background" ||
      key == "exp_bar_fill" || key == "exp_progress_bar" || key == "exp_text" || key == "exp_level" ||
      key == "experience_bar" || key == "experience_level" || key == "xp_bar" || key == "xp_level" ||
      key == "level_number" || key == "progress_text_label" || key == "exp_bar_and_level" || key == "exp_level_text")
    return Part::Xp;
  if (auto *sprite = componentOf(control, tables.sprite)) {
    const auto path = gameString(sprite, 0x28);
    if (path == "textures/ui/experiencebarempty" || path == "textures/ui/experiencenub" ||
        path == "textures/ui/experiencebarfull")
      return Part::Xp;
  }
  return {};
}

bool hotbarRoot(void *control) {
  const auto key = gameString(control, 0x20);
  return key.substr(0, key.find('@')) == "hotbar";
}

struct Geometry {
  Vec local, size;
};
struct Change {
  uintptr_t identity;
  Geometry before, after;
  Vec vanillaPos;
};
struct Node {
  void *control;
  size_t parent;
  uintptr_t id;
  Vec pos;
  Geometry geometry;
  std::optional<Part> part;
  bool visible, moved = false;
};
constexpr size_t noParent = size_t(-1);
// Numeric identities are compared only against controls rediscovered from the live root.
uintptr_t identity(void *p, void *owner) {
  return reinterpret_cast<uintptr_t>(p) ^ (reinterpret_cast<uintptr_t>(owner) * 0x9e3779b97f4a7c15ULL);
}
// Controls whose own drawing ignores the control size: item pictures in a resized hotbar.
thread_local std::vector<const void *> hotbarIcons;
// Texts to draw larger. Their stored font must stay untouched: the game would measure them again and move the whole bar.
struct Text {
  const void *control;
  float scale;
};
thread_local std::vector<Text> texts;
struct Walk {
  std::vector<Node> nodes;
  bool hud = false;
  bool visit(void *c, void *owner, size_t parent, int depth) {
    if (!c || !owner || depth > 80 || nodes.size() >= 4096) return false;
    auto g = read<Geometry>(c, 0x38);
    if (!valid(g.local) || !valid(g.size)) return false;
    const auto flags = read<uint16_t>(c, 0x18);
    const auto native = renderer(custom(c));
    const bool visible = (flags & 0x10) && (parent == noParent || nodes[parent].visible);
    hud |= visible && native.has_value();
    auto part = native;
    // The game nests the whole hotbar inside the XP bar's controls (seen in 1.26.71.1).
    if (!part && hotbarRoot(c)) part = Part::Hotbar;
    if (!part && parent != noParent) part = nodes[parent].part;
    if (!part && parent != noParent) {
      auto candidate = named(c);
      if (candidate && g.size.y <= nodes.front().geometry.size.y * 0.4f) part = candidate;
    }
    Vec pos = read<Vec>(c, 0x10);
    if (flags & 1) {
      const auto origin = parent == noParent ? Vec{} : nodes[parent].pos;
      pos = {origin.x + g.local.x, origin.y + g.local.y};
    }
    if (!valid(pos)) return false;
    const auto i = nodes.size();
    nodes.push_back({c, parent, identity(c, owner), pos, g, part, visible});
    const auto kids = read<Range>(c, 0x90);
    const size_t count = kids.count(16, 4096);
    for (size_t k = 0; k < count; ++k)
      if (!visit(kids.at(16 * k), kids.at(16 * k + 8), i, depth + 1)) return false;
    return true;
  }
};
void include(std::optional<Rect> &box, Rect r) {
  if (!box) {
    box = r;
    return;
  }
  const float x = std::min(box->x, r.x), y = std::min(box->y, r.y);
  box = Rect{x, y, std::max(box->x + box->w, r.x + r.w) - x, std::max(box->y + box->h, r.y + r.h) - y};
}

// What to put back, found again by identity in the live tree.
thread_local std::vector<Change> changes;
thread_local uintptr_t lastRoot{};
void restore(void *c, void *owner, int depth, int &budget) {
  if (!c || !owner || depth > 80 || --budget < 0) return;
  const auto id = identity(c, owner);
  auto it = std::lower_bound(changes.begin(), changes.end(), id,
                             [](const Change &entry, uintptr_t key) { return entry.identity < key; });
  if (it != changes.end() && it->identity == id) {
    auto current = read<Geometry>(c, 0x38);
    if (!std::memcmp(&current.local, &it->after.local, sizeof(Vec))) {
      write(c, 0x38, it->before.local);
      write(c, 0x10, it->vanillaPos);
    }
    if (!std::memcmp(&current.size, &it->after.size, sizeof(Vec))) write(c, 0x40, it->before.size);
    write(c, 0x18, uint16_t(read<uint16_t>(c, 0x18) | 1));
  }
  auto kids = read<Range>(c, 0x90);
  for (size_t k = 0, n = kids.count(16, 4096); k < n && budget > 0; ++k)
    restore(kids.at(k * 16), kids.at(k * 16 + 8), depth + 1, budget);
}
struct Root {
  void *control, *owner;
};
Root root(void *tree) {
  auto *manager = read<void *>(tree, 0x50);
  return manager ? read<Root>(manager, 8) : Root{};
}
// The game also lays the HUD out between frames, and arranges parts around each other's size. So the tree only holds our
// values while it is drawn; everything else, touches included, sees the vanilla places.
thread_local bool drawing{};
void putBack(void *tree) {
  if (!changes.empty()) {
    const auto r = root(tree);
    if (identity(r.control, r.owner) == lastRoot) {
      int budget = 4096;
      restore(r.control, r.owner, 0, budget);
    }
  }
  changes.clear();
  hotbarIcons.clear();
  texts.clear();
}
// A menu over the HUD gets drawn after it. Touches belong to that menu then, wherever the hotbar is.
bool hudTree{}, coveredNow{};
std::atomic_bool covered{};
// Always drawn on top of the HUD: hud_crosshair_screen, toast_screen, debug_screen.
bool ignoredScreen(std::string_view name) {
  return name.starts_with("hud_") || name == "toast_screen" || name == "debug_screen";
}
void onRender(void *tree, void *ctx) {
  drawing = live;
  hudTree = false;
  render.original.load()(tree, ctx);
  if (drawing) {
    const std::string_view name = gameString(root(tree).control, 0x20);
    if (hudTree) {
      covered = coveredNow;
      coveredNow = false;
    } else if (!ignoredScreen(name)) {
      coveredNow = true;
    }
#ifdef HUDKIT_DEBUG
    static std::string last, now;
    if (hudTree) {
      if (now != last && debugLog) debugLog->info("screens drawn: {}", now);
      last = now;
      now.clear();
    }
    if (now.size() < 300) now += std::string(name) + (hudTree ? "(hud) " : " ");
#endif
  }
  if (drawing) putBack(tree);
  drawing = false;
}
void onLayout(void *tree, int first, int second) {
  if (drawing) putBack(tree);
  layout.original.load()(tree, first, second);
  if (!drawing) return;
  const Vec gui = read<Vec>(tree, 0x18);
  auto r = root(tree);
  Walk walk;
  if (!screen(gui) || !walk.visit(r.control, r.owner, noParent, 0) || !walk.hud) return;
  hudTree = true;
  const auto surface = pl::modmenu::getHudSurfaceSize();
  if (!screen({surface.width, surface.height})) return;
  const float sx = surface.width / gui.x, sy = surface.height / gui.y;
#ifdef HUDKIT_DEBUG
  static int dumps = 0;
  if (dumps < 3 && debugLog) {
    ++dumps;
    for (size_t i = 0; i < walk.nodes.size(); ++i) {
      const auto &n = walk.nodes[i];
      if (!n.visible) continue;
      auto *label = componentOf(n.control, tables.label);
      debugLog->info("node {} < {} part {} '{}' {},{} {}x{} draws {:x} font {}", i, n.parent == noParent ? -1 : int(n.parent),
                     n.part ? index(*n.part) : -1, std::string(gameString(n.control, 0x20)), n.pos.x, n.pos.y,
                     n.geometry.size.x, n.geometry.size.y, custom(n.control), label ? read<float>(label, 0x13c) : 0.f);
    }
  }
#endif
  Boxes boxes{};
  for (const auto &node : walk.nodes) {
    const auto size = node.geometry.size;
    if (!node.visible || !node.part || size.x <= 0 || size.y <= 0 || size.x > gui.x || size.y > gui.y ||
        (*node.part == Part::Hotbar && !barReady))
      continue;
    // These four are 1x1 points from which the game draws ten icons, to the right or (hunger, air) to the left.
    constexpr float kIcons = 81, kIcon = 9;
    Rect box{node.pos.x, node.pos.y, size.x, size.y};
    if (size.x <= 1 && (*node.part == Part::Hearts || *node.part == Part::Armor)) box = {box.x, box.y, kIcons, kIcon};
    if (size.x <= 1 && (*node.part == Part::Hunger || *node.part == Part::Air))
      box = {box.x + size.x - kIcons, box.y, kIcons, kIcon};
    include(boxes[index(*node.part)], {box.x * sx, box.y * sy, box.w * sx, box.h * sy});
  }
  Parts<Transform> transforms{};
  {
    std::lock_guard guard(lockState);
    for (int i = 0; i < index(Part::Dpad); ++i) {
      state.vanilla[i] = boxes[i];
      if (boxes[i]) transforms[i] = transform(*boxes[i], state.settings[i], surface.width, surface.height);
    }
    state.active = transforms;
    state.seen = Clock::now();
  }
  lastRoot = identity(r.control, r.owner);
  for (auto &node : walk.nodes) {
    if (!node.part || node.parent == noParent) continue;
    const auto t = transforms[index(*node.part)];
    // An unchanged part inside a moved one (the hotbar inside the XP group) must be put back where it was.
    if (t.idle() && !walk.nodes[node.parent].moved) continue;
    node.moved = true;
    const auto origin = walk.nodes[node.parent].pos;
    const auto size = node.geometry.size;
    const auto before = node.pos;
    node.pos = Transform{t.scale, t.x / sx, t.y / sy}.apply(node.pos);
    Geometry next{{node.pos.x - origin.x, node.pos.y - origin.y}, {size.x * t.scale, size.y * t.scale}};
    changes.push_back({node.id, node.geometry, next, before});
    if (t.scale != 1 && componentOf(node.control, tables.label)) texts.push_back({node.control, t.scale});
    if (*node.part == Part::Hotbar && gameString(node.control, 0x20) == "item_icon") hotbarIcons.push_back(node.control);
    write(node.control, 0x38, next);
    write(node.control, 0x10, node.pos);
  }
  std::sort(changes.begin(), changes.end(), [](auto &a, auto &b) { return a.identity < b.identity; });
}

// PROVEN — non-trivial 16-byte return in X8, matching the game's matrix guard.
// Keep its lifetime inside this custom draw, including early returns.
struct MatrixFrame {
  void *stack;
  float *matrix;
  ~MatrixFrame();
};
MatrixFrame (*pushMatrix)(void *, bool);
void (*popMatrix)(MatrixFrame *);
MatrixFrame::~MatrixFrame() { popMatrix(this); }

void onDraw(void *component, void *ctx, void *client, int pass) {
  auto original = draw.original.load();
  auto *render = read<void *>(component, 0x20);
  if (!live || !render) return original(component, ctx, client, pass);
  const auto vt = read<uintptr_t>(render, 0) - base;
  auto part = renderer(vt);
  if (!part && std::find(hotbarIcons.begin(), hotbarIcons.end(), read<void *>(component, 8)) != hotbarIcons.end())
    part = Part::Hotbar;
  // The base renderer edits its children. Their layout was already scaled.
  if (!part || vt == tables.bar || vt == tables.cooldown) return original(component, ctx, client, pass);
  float scale;
  {
    std::lock_guard guard(lockState);
    scale = state.fresh() ? state.active[index(*part)].scale : 1;
  }
  auto *control = read<void *>(component, 8);
  auto *sc = read<void *>(ctx, 0x10);
  auto *camera = sc ? read<char *>(sc, 0x18) : nullptr;
  if (scale == 1 || !control || !camera) return original(component, ctx, client, pass);
  const Vec pivot = read<Vec>(control, 0x10);
  auto frame = pushMatrix(camera + 0x48, false);
  auto *m = frame.matrix;
  if (m && valid(pivot)) {
    for (int i = 0; i != 4; ++i) {
      m[12 + i] += (1 - scale) * (pivot.x * m[i] + pivot.y * m[4 + i]);
      m[i] *= scale;
      m[4 + i] *= scale;
    }
  }
  // The slots overlay adds the control height to the origin (8deb784..794).
  // Under the scoped scale it needs the pre-scale height.
  const Vec size = read<Vec>(control, 0x40);
  if (vt == tables.slots) write(control, 0x40, Vec{size.x / scale, size.y / scale});
  original(component, ctx, client, pass);
  if (vt == tables.slots) write(control, 0x40, size);
}

void onText(void *label, void *ctx) {
  auto original = text.original.load();
  const auto it = std::find_if(texts.begin(), texts.end(), [c = read<void *>(label, 8)](const Text &t) { return t.control == c; });
  if (!live || it == texts.end()) return original(label, ctx);
  const float font = read<float>(label, 0x13c);
  // The game cuts the box down to whole units (8d9aa58) and shortens a text that no longer fits to "...": round up.
  auto *control = read<void *>(label, 8);
  const Vec size = read<Vec>(control, 0x40);
  write(control, 0x40, Vec{std::ceil(size.x) + 0.5f, std::ceil(size.y) + 0.5f});
  write(label, 0x13c, font * it->scale);
  original(label, ctx);
  write(label, 0x13c, font);
  write(control, 0x40, size);
}

Transform barTransform(void *gui) {
  if (!live || !barReady) return {};
  std::lock_guard guard(lockState);
  if (!state.fresh()) return {};
  auto t = state.active[index(Part::Hotbar)];
  const auto pixels = read<Vec>(gui, 0x40);
  const auto surface = pl::modmenu::getHudSurfaceSize();
  if (screen(pixels) && screen({surface.width, surface.height})) {
    t.x *= pixels.x / surface.width;
    t.y *= pixels.y / surface.height;
  }
  return t;
}
Area onBounds(void *gui, const Area *input) {
  const Area original = bounds.original.load()(gui, input);
#ifdef HUDKIT_DEBUG
  static int left = 6;
  const auto moved = barTransform(gui).apply(original);
  if (left > 0 && debugLog && !barTransform(gui).idle()) {
    --left;
    debugLog->info("bounds {}-{} x {}-{} -> {}-{} x {}-{}", original.left, original.right, original.top, original.bottom,
                   moved.left, moved.right, moved.top, moved.bottom);
  }
#endif
  return barTransform(gui).apply(original);
}
bool check(void *gui, CheckFn original) {
  const auto t = barTransform(gui);
  if (t.idle()) return original(gui);
  struct Point {
    int16_t x, y;
  };
  const auto pos = read<Point>(gui, 0x82);
  const auto inverse = [s = t.scale](float v) {
    return static_cast<int16_t>(std::clamp(std::round(v / s), -32768.f, 32767.f));
  };
  const Point mapped{inverse(pos.x - t.x), inverse(pos.y - t.y)};
  write(gui, 0x82, mapped);
  const bool result = original(gui);
#ifdef HUDKIT_DEBUG
  static int left = 60;
  if (left > 0 && debugLog) {
    --left;
    debugLog->info("check point {},{} -> {},{} t {} {},{} gui40 {},{} gui48 {},{} = {}", pos.x, pos.y, mapped.x, mapped.y,
                   t.scale, t.x, t.y, read<Vec>(gui, 0x40).x, read<Vec>(gui, 0x40).y, read<Vec>(gui, 0x48).x,
                   read<Vec>(gui, 0x48).y, result);
  }
#endif
  write(gui, 0x82, pos);
  return result;
}
bool onHit(void *gui) { return check(gui, hit.original.load()); }
bool onTap(void *gui) { return check(gui, tap.original.load()); }

// The game stores the FNV-1a of the binding at button+0xc0.
constexpr uint32_t binding(std::string_view name) {
  uint32_t hash = 2166136261u;
  for (unsigned char c : name) hash = (hash ^ c) * 16777619u;
  return hash;
}
bool actionButton(uint32_t id) {
  switch (id) {
  case binding("button.destroy_or_attack"):
  case binding("button.build_or_interact"):
  case binding("button.jump"):
  case binding("button.sneak"):
  case binding("button.sneak_toggle"):
  case binding("button.ascend"):
  case binding("button.descend"):
  case binding("button.dismount"):
  case binding("button.sprint"):
  case binding("button.sprint_toggle"):
    return true;
  default:
    return false;
  }
}

// Every finger enters the game here, in screen pixels: button 1 state 1 = down, 1/0 = up, 0 = move. The game keeps testing
// the vanilla hotbar, so a finger that lands on the moved one is shifted there for as long as it stays down.
void onFeed(char button, char down, short x, short y, int id) {
  static std::array<Vec, 12> shift{};
  const auto original = feed.original.load();
  if (id < 0 || id >= int(shift.size())) return original(button, down, x, y, id);
  auto &by = shift[id];
  if (button == 1 && down == 1) {
    by = {};
    std::lock_guard guard(lockState);
    const auto t = state.active[index(Part::Hotbar)];
    const auto &box = state.vanilla[index(Part::Hotbar)];
    if (live && !covered && state.fresh() && box && !t.idle()) {
      const Vec p{float(x), float(y)}, back{(p.x - t.x) / t.scale, (p.y - t.y) / t.scale};
      const auto inside = [&](Vec v) { return v.x >= box->x && v.x < box->x + box->w && v.y >= box->y && v.y < box->y + box->h; };
      if (inside(back)) by = {back.x - p.x, back.y - p.y};
      // Nothing is drawn at the old place any more: the finger must reach the world, not an invisible slot.
      else if (inside(p)) by = {0, box->y - box->h * 1.5f - p.y};
    }
#ifdef HUDKIT_DEBUG
    if (debugLog) debugLog->info("finger {} down {},{} shifted {},{} covered {}", id, x, y, by.x, by.y, covered.load());
#endif
  }
  original(button, down, short(std::lround(x + by.x)), short(std::lround(y + by.y)), id);
  if (button == 1 && !down) by = {};
}
void onTouchButton(void *button, void *events, void *input, int direction) {
  const auto original = touchButton.original.load();
  if (!live || !buttonsStill || !actionButton(read<uint32_t>(button, 0xc0)))
    return original(button, events, input, direction);

  constexpr size_t owner = 0x100, keepHeld = 0x119;
  constexpr size_t stride = 0x18, phase = 4, excluded = 0x11, available = 0x14;
  const auto points = read<Range>(input, 0);
  const auto count = points.count(stride, 12);
  auto point = [&](size_t i) { return reinterpret_cast<void *>(points.begin + i * stride); };
  const int previous = read<int>(button, owner);
  unsigned downs = 0;
  bool extend = false;
  for (size_t i = 0; i < count; ++i) {
    auto *p = point(i);
    if (previous == -1) {
      if (read<int>(p, phase) == 0 && read<int>(p, available) == 1) downs |= 1u << i;
    } else if (read<int>(p, 0) == previous) {
      extend = read<int>(p, phase) == 1 && read<uint8_t>(p, excluded) && !read<uint8_t>(button, keepHeld);
      break;
    }
  }
  // Borrow the native hold-outside-bounds path only for a continuing excluded contact.
  if (extend) write(button, keepHeld, uint8_t{1});
  original(button, events, input, direction);
  if (extend) write(button, keepHeld, uint8_t{0});

  // Shared buttons assign an owner without consuming the point. Double-tap
  // sneak consumes the first DOWN without assigning an owner. The dispatcher
  // carries +11 by ID until lift, and both look acquisition loops skip it.
  if (!downs) return;
  const int current = read<int>(button, owner);
  for (size_t i = 0; i < count; ++i) {
    if (!(downs & (1u << i))) continue;
    auto *p = point(i);
    if (read<int>(p, 0) == current || read<int>(p, available) == 0) write(p, excluded, uint8_t{1});
  }
}

int onMode(void *options) { return live && padReady && usePad ? 2 : mode.original.load()(options); }
thread_local bool measuringPad{};
thread_local Vec padViewport{};
Area onSafe(void *gui) {
  if (measuringPad) padViewport = read<Vec>(gui, 0x48);
  return safe.original.load()(gui);
}
Area onPad(void *touch) {
  const bool active = live && padReady && usePad;
  measuringPad = active;
  padViewport = {};
  const Area a = pad.original.load()(touch);
  measuringPad = false;
  if (!active || !screen(padViewport) || !valid({a.left, a.top}) || !valid({a.right, a.bottom}) ||
      !(a.right > a.left && a.bottom > a.top))
    return a;
  const auto surface = pl::modmenu::getHudSurfaceSize();
  if (!screen({surface.width, surface.height})) return a;
  const float sx = surface.width / padViewport.x, sy = surface.height / padViewport.y;
  const Rect box{a.left * sx, a.top * sy, (a.right - a.left) * sx, (a.bottom - a.top) * sy};
  std::lock_guard guard(lockState);
  state.vanilla[index(Part::Dpad)] = box;
  auto t = transform(box, state.settings[index(Part::Dpad)], surface.width, surface.height);
  t.x /= sx;
  t.y /= sy;
  return t.apply(a);
}

uintptr_t resolve(std::string_view pattern, bool hooked = true) {
  constexpr auto module = "libminecraftpe.so";
  auto addr = pl::memory::resolveSignature(pattern, module);
  if (addr || !hooked) return addr;
  for (int i = 0; i < 16; ++i)
    pattern.remove_prefix(pattern.find(' ') + 1);
  const auto tail = pl::memory::resolveSignature(pattern, module);
  return tail ? tail - 16 : 0;
}
void install(pl::log::Logger &log) {
#ifdef HUDKIT_DEBUG
  debugLog = &log;
#endif
  const auto id = modsupport::buildId();
  if (modsupport::checkBuild(id) != modsupport::Build::Ok) {
    log.warn("HudKit disabled, missing or unsupported Minecraft build ID");
    return;
  }
  tables = id == modsupport::kGameBuildIds[0] ? oldBuild : newBuild;
  auto target = resolve(sig::Layout);
  const auto push = resolve(sig::PushMatrix, false);
  const auto pop = resolve(sig::PopMatrixEnd, false);
  if (!target || !push || !pop) {
    log.warn("HudKit disabled, layout or matrix signature missing");
    return;
  }
  base = target - tables.layout;
  pushMatrix = reinterpret_cast<decltype(pushMatrix)>(push);
  popMatrix = reinterpret_cast<decltype(popMatrix)>(pop - 0x98);
  if (!draw.attach(resolve(sig::DrawCustom), onDraw) || !layout.attach(target, onLayout) ||
      !render.attach(resolve(sig::RenderTree), onRender)) {
    draw.handle.reset();
    layout.handle.reset();
    log.warn("HudKit disabled, layout or custom drawing hook unavailable");
    return;
  }
  // Slot +0x90 of the label component draws it (9268dcc..dd4).
  if (!text.attach(read<uintptr_t>(reinterpret_cast<void *>(base + tables.label), 0x90), onText))
    log.warn("HudKit: text keeps its size, label drawing hook unavailable");
  barReady = bounds.attach(resolve(sig::BarBounds), onBounds) && hit.attach(resolve(sig::BarHit), onHit) &&
             tap.attach(resolve(sig::BarTap), onTap);
  if (!barReady) {
    hit.handle.reset();
    bounds.handle.reset();
    log.warn("HudKit hotbar disabled, touch hooks incomplete");
  }
  padReady = safe.attach(resolve(sig::SafeArea), onSafe) && pad.attach(resolve(sig::PadBounds), onPad) &&
             mode.attach(resolve(sig::TouchMode), onMode);
  if (!padReady) {
    pad.handle.reset();
    safe.handle.reset();
    log.warn("HudKit D-pad disabled, native control hooks incomplete");
  }
  if (!feed.attach(resolve(sig::TouchFeed), onFeed))
    log.warn("HudKit: a moved hotbar cannot be tapped, touch hook unavailable");
  if (!touchButton.attach(resolve(sig::TouchButton), onTouchButton))
    log.warn("HudKit still buttons disabled, touch button signature or hook unavailable");
  live = true;
  log.info("HudKit game hooks installed on {}", id);
}
} // namespace

void installAsync(pl::log::Logger &log) {
  if (!installer.valid()) installer = std::async(std::launch::async, [&log] { install(log); });
}
void uninstall() {
  if (installer.valid()) installer.get();
  live = false;
  feed.handle.reset();
  touchButton.handle.reset();
  mode.handle.reset();
  pad.handle.reset();
  safe.handle.reset();
  tap.handle.reset();
  hit.handle.reset();
  bounds.handle.reset();
  render.handle.reset();
  layout.handle.reset();
  text.handle.reset();
  draw.handle.reset();
  std::lock_guard guard(lockState);
  state = {};
  usePad = false;
  buttonsStill = false;
}
bool isInstalled() { return live; }
bool hudVisible() {
  std::lock_guard guard(lockState);
  return live && state.fresh();
}
std::optional<core::Rect> vanillaRect(core::Part p) {
  std::lock_guard guard(lockState);
  if (!live || !state.fresh() || unsigned(index(p)) >= core::kPartCount || (p == Part::Dpad && !usePad))
    return {};
  return state.vanilla[index(p)];
}
bool supported(core::Part p) { return vanillaRect(p).has_value(); }
void setPlacement(core::Part p, const core::Placement &value) {
  if (unsigned(index(p)) >= core::kPartCount || !std::isfinite(value.dx) || !std::isfinite(value.dy) ||
      !std::isfinite(value.scale))
    return;
  std::lock_guard guard(lockState);
  state.settings[index(p)] = {std::clamp(value.dx, -1.f, 1.f), std::clamp(value.dy, -1.f, 1.f),
                              std::clamp(value.scale, 0.5f, 3.f)};
}
void setButtonsStill(bool on) { buttonsStill = on; }
void setDpad(bool enabled) {
  std::lock_guard guard(lockState);
  usePad = enabled;
  if (!enabled) state.vanilla[index(Part::Dpad)].reset();
}
} // namespace hudkit
