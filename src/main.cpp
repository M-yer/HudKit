#include "editor.hpp"
#include "font.hpp"
#include "glyph.hpp"
#include "hud_core.hpp"
#include "hud_hooks.hpp"
#include "keycap.hpp"
#include "mod_support.hpp"

#include <pl/Input.hpp>
#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>
#include <pl/ModMenuConfig.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace hudkit {
namespace {

template <class T>
bool saveValue(const std::filesystem::path &file, const T &value) {
  std::error_code ec;
  std::filesystem::create_directories(file.parent_path(), ec);
  return !ec && static_cast<bool>(std::ofstream(file) << value << std::flush);
}

std::string readFileText(const std::filesystem::path &file) {
  std::ifstream in(file);
  if (!in) return {};
  return std::string(std::istreambuf_iterator<char>(in), {});
}

}  // namespace

class Mod {
  std::atomic_bool active_{false};
  std::atomic_bool enabled_{true};
  std::atomic_bool useDpad_{false};
  std::atomic_bool buttonsStill_{true};
  std::atomic_bool stopWatcher_{false};
  std::once_flag touchRegOnce_;

  std::filesystem::path enabledFile_, buttonsFile_, layoutFile_, gridFile_;
  std::string buildId_, version_, modId_;
  modsupport::Build build_ = modsupport::Build::Unknown;

  mutable std::mutex stateMutex_;
  std::array<core::Placement, core::kPartCount> placements_ = core::defaultPlacements();

  Editor editor_;
  std::mutex overlayMutex_;
  std::mutex saveMutex_;
  std::future<void> saver_;
  std::thread watcher_;

  void pushAllToGame() {
    const bool on = enabled_.load(std::memory_order_acquire);
    const bool dpad = on && useDpad_.load(std::memory_order_acquire);
    std::array<core::Placement, core::kPartCount> copy;
    if (on) {
      std::lock_guard lock(stateMutex_);
      copy = placements_;
    } else {
      copy = core::defaultPlacements();
    }
    for (int i = 0; i < core::kPartCount; ++i) {
      const auto part = static_cast<core::Part>(i);
      hudkit::setPlacement(part, copy[static_cast<size_t>(i)]);
    }
    hudkit::setDpad(dpad);
    hudkit::setButtonsStill(on && buttonsStill_.load(std::memory_order_acquire));
  }

  void savePlacements(const std::array<core::Placement, core::kPartCount> &next) {
    {
      std::lock_guard lock(stateMutex_);
      placements_ = next;
    }
    saveValue(layoutFile_, core::save(next));
  }

  void syncOverlay() {
    std::lock_guard lock(overlayMutex_);
    if (!active_.load(std::memory_order_acquire) || !enabled_.load(std::memory_order_acquire) || !hudkit::hudVisible()) {
      pl::modmenu::submitDrawCommands(kModuleId, {});
      return;
    }

    std::vector<pl::modmenu::DrawCommand> cmds;
    if (editor_.isOpen()) editor_.appendDrawCommands(cmds);
    pl::modmenu::submitDrawCommands(kModuleId, cmds);
  }

  bool handleTouch(const pl::input::TouchEvent &event) {
    if (!active_.load(std::memory_order_acquire) || !enabled_.load(std::memory_order_acquire)) return false;

    return editor_.isOpen() && editor_.onTouch(event);
  }

  void openEditorFromMenu() {
    if (!enabled_.load(std::memory_order_acquire)) {
      publishMenu("Enable HudKit first.");
      return;
    }
    if (!hudkit::hudVisible()) {
      publishMenu("Enter a world first to open the HUD editor.");
      return;
    }
    pl::modmenu::requestCloseMenu();
    openEditor();
  }

  void openEditor() {
    if (!enabled_.load(std::memory_order_acquire) || !hudkit::hudVisible()) return;
    std::array<core::Placement, core::kPartCount> copy;
    {
      std::lock_guard lock(stateMutex_);
      copy = placements_;
    }
    if (editor_.open(copy, useDpad_.load(std::memory_order_acquire))) {
      syncOverlay();
    }
  }

  void toggleEditorFromButton() {
    if (!enabled_.load(std::memory_order_acquire)) return;
    if (editor_.isOpen()) {
      editor_.closeSafely();
    } else {
      openEditor();
    }
  }

  void resetAll(const std::string &notice) {
    const auto defaults = core::defaultPlacements();
    savePlacements(defaults);
    pushAllToGame();
    editor_.syncPlacements(defaults, useDpad_.load(std::memory_order_acquire));
    syncOverlay();
    publishMenu(notice);
  }

  void publishMenu(const std::string &result) {
    using N = pl::modmenu::ConfigNodeV2;
    using T = pl::modmenu::ConfigControlTypeV2;
    const auto row = [](std::string key, std::string title, std::string section, T type) {
      N node;
      node.id = node.key = std::move(key);
      node.category = "main";
      node.title = std::move(title);
      node.section = std::move(section);
      node.type = type;
      return node;
    };

    pl::modmenu::ConfigSchemaBuilder schema;
    schema.category("main", "HudKit").defaultCategory("main");

    auto openBtn = row("openEditor", "Open HUD editor", "HUD Editor", T::Button);
    openBtn.description = "Drag HUD parts to move them and use the corner handle or - / + to resize. Tap Free to switch to Grid.";
    schema.node(std::move(openBtn));

    auto stillToggle = row("buttonsStill", "Buttons don't turn the camera", "Controls", T::Toggle);
    stillToggle.description = "A finger on attack, interact, jump or sneak only presses the button. Another finger can still look around.";
    stillToggle.defaultValue = "true";
    stillToggle.currentValue = buttonsStill_.load(std::memory_order_acquire) ? "true" : "false";
    stillToggle.hasCurrentValue = true;
    schema.node(std::move(stillToggle));

    auto resetBtn = row("resetAll", "Reset all", "HUD Editor", T::Button);
    resetBtn.description = "Put every HUD part back to its normal place and size.";
    schema.node(std::move(resetBtn));

    schema.node(row("saveLog", "Save log to Downloads", "Diagnostics", T::Button));
    if (!result.empty()) schema.node(row("result", result, "Diagnostics", T::Info));
    pl::modmenu::setConfigSchemaJson(kModuleId, schema.toJson());
  }

  void saveLog(const std::filesystem::path &configDir) {
    std::lock_guard lock(saveMutex_);
    if (saver_.valid() && saver_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    publishMenu("Saving log...");
    saver_ = std::async(std::launch::async, [this, configDir] {
      std::string supportedList;
      for (int i = 0; i < core::kPartCount; ++i) {
        const auto part = static_cast<core::Part>(i);
        if (hudkit::supported(part)) {
          if (!supportedList.empty()) supportedList += ", ";
          supportedList += core::kPartKeys[static_cast<size_t>(i)];
        }
      }
      if (supportedList.empty()) supportedList = "(none)";

      std::string layoutText;
      {
        std::lock_guard stateLock(stateMutex_);
        layoutText = core::save(placements_);
      }

      const bool dpadOn = useDpad_.load(std::memory_order_acquire);
      const std::string header =
          "HudKit " + version_ + "\nGame build: " + modsupport::buildName(build_) + " " + buildId_ +
          "\nModule: " + (enabled_.load(std::memory_order_acquire) ? "on" : "off") +
          "\nUse D-pad: " + (dpadOn ? "on" : "off") +
          "\nHooks: " + (hudkit::isInstalled() ? "installed" : "not installed") +
          "\nHUD visible: " + (hudkit::hudVisible() ? "yes" : "no") +
          "\nSupported parts: " + supportedList + "\n\n--- layout ---\n" + layoutText;

      publishMenu(modsupport::writeLog("HudKit-log", header + "\n--- logcat ---\n" + modsupport::processLog(),
                                       {"/sdcard/Download", modsupport::appStorageDir(), configDir}));
    });
  }

  void startWatcher() {
    stopWatcher_.store(false, std::memory_order_release);
    watcher_ = std::thread([this] {
      bool wasInstalled = false;
      bool wasVisible = false;
      while (!stopWatcher_.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (stopWatcher_.load(std::memory_order_acquire)) break;

        const bool installed = hudkit::isInstalled();
        if (installed && !wasInstalled) {
          pushAllToGame();
        }
        wasInstalled = installed;

        const bool vis = hudkit::hudVisible();
        editor_.tick(useDpad_.load(std::memory_order_acquire));

        if (vis != wasVisible) syncOverlay();
        wasVisible = vis;
      }
    });
  }

  void stopWatcher() {
    stopWatcher_.store(true, std::memory_order_release);
    if (watcher_.joinable()) watcher_.join();
  }

public:
  static Mod &instance() {
    static Mod mod;
    return mod;
  }

  bool load(pl::mod::ModContext &ctx) {
    version_ = ctx.info().version;
    buildId_ = modsupport::buildId();
    build_ = modsupport::checkBuild(buildId_);
    ctx.logger().info("HudKit {} loaded, build {} ({})", version_, modsupport::buildName(build_), buildId_);
    return true;
  }

  bool enable(pl::mod::ModContext &ctx) {
    enabledFile_ = ctx.configDir() / "enabled.txt";
    buttonsFile_ = ctx.configDir() / "buttons-still.txt";
    layoutFile_ = ctx.configDir() / "layout.txt";
    gridFile_ = ctx.configDir() / "grid.txt";
    bool grid = false;
    if (std::ifstream in(gridFile_); in >> grid) editor_.setGrid(grid);
    modId_ = ctx.id();

    bool on = true;
    if (std::ifstream in(enabledFile_); !(in >> on)) on = true;
    enabled_.store(on, std::memory_order_release);

    // The D-pad is not ready: no switch in the menu, and an old saved "on" is ignored.
    bool still = true;
    if (std::ifstream in(buttonsFile_); !(in >> still)) still = true;
    buttonsStill_.store(still, std::memory_order_release);

    {
      std::lock_guard lock(stateMutex_);
      placements_ = core::load(readFileText(layoutFile_));
    }

    editor_.setCallbacks(
        [this](const Editor::Placements &saved) {
          savePlacements(saved);
          saveValue(gridFile_, editor_.grid());
        },
        [this]() { syncOverlay(); });

    const bool module =
        pl::modmenu::ModuleBuilder(kModuleId, "HudKit")
            .description("Move and resize your hearts, hunger, XP bar and hotbar.")
            .modId(ctx.id())
            .defaultEnabled(on)
            .onToggle([this, &log = ctx.logger()](std::string_view, bool value) {
              enabled_.store(value, std::memory_order_release);
              if (!value) editor_.closeSafely();
              pushAllToGame();
              syncOverlay();
              if (!saveValue(enabledFile_, value)) log.warn("HudKit: could not save module toggle");
            })
            .onConfigChanged([this, &ctx](std::string_view, std::string_view key, std::string_view value) {
              if (key == "openEditor") return openEditorFromMenu();
              if (key == "resetAll") return resetAll("HUD layout reset to defaults.");
              if (key == "saveLog") return saveLog(ctx.configDir());
              if (key == "buttonsStill") {
                const bool next = (value == "true" || value == "1");
                buttonsStill_.store(next, std::memory_order_release);
                if (!saveValue(buttonsFile_, next)) ctx.logger().warn("HudKit: could not save button setting");
                pushAllToGame();
                return publishMenu({});
              }
            })
            .registerModule();

    const bool button = pl::modmenu::ButtonBuilder(kButtonId, "HUD Editor")
                            .moduleId(kModuleId)
                            .modId(ctx.id())
                            .label("H")
                            .behavior(pl::modmenu::ButtonBehavior::Click)
                            .styleColors(keycap::kClear, keycap::kClear, keycap::kClear)
                            .sizeScale(1.2f, 1.2f)
                            .svgIcon(keycap::svg(kEditorGlyph, false))
                            .activeSvgIcon(keycap::svg(kEditorGlyph, true))
                            .onEvent([this](std::string_view, pl::modmenu::ButtonEvent event, float) {
                              if (event == pl::modmenu::ButtonEvent::Click) toggleEditorFromButton();
                            })
                            .registerButton();

    if (!pl::modmenu::registerFont(kFontId, kFont)) {
      ctx.logger().warn("HudKit: Monocraft font not accepted, using default font");
    }
    if (!module || !button) {
      ctx.logger().error("HudKit: menu registration failed (module={}, button={})", module, button);
    }

    active_.store(true, std::memory_order_release);
    std::call_once(touchRegOnce_, [this] {
      pl::input::registerTouchCallback([this](const pl::input::TouchEvent &event) { return handleTouch(event); });
    });

    publishMenu({});
    if (build_ == modsupport::Build::Mismatch) {
      ctx.logger().error("HudKit: game build {} is not 1.26.70.3 or 1.26.71.1, hooks disabled", buildId_);
      return true;
    }

    installAsync(ctx.logger());
    pushAllToGame();
    startWatcher();
    syncOverlay();
    return true;
  }

  bool disable(pl::mod::ModContext &) {
    editor_.closeSafely();
    active_.store(false, std::memory_order_release);
    stopWatcher();
    pl::modmenu::submitDrawCommands(kModuleId, {});
    pl::modmenu::unregisterButton(kButtonId);
    pl::modmenu::unregisterModule(kModuleId);
    if (saver_.valid()) saver_.wait();
    hudkit::uninstall();
    return true;
  }

  bool unload(pl::mod::ModContext &ctx) { return disable(ctx); }
};

}  // namespace hudkit

PL_REGISTER_MOD(hudkit::Mod, hudkit::Mod::instance())
