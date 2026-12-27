#pragma once
// Exact-build gate and one-tap log export.
// No game memory is touched here, so both helpers are safe on any thread.

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>

#include <elf.h>
#include <link.h>
#include <unistd.h>

namespace modsupport {

// GNU build IDs of libminecraftpe.so arm64.
inline constexpr std::string_view kGameBuildIds[] = {
    "c49cfa3e05869104c8915406b8865945b9d9c8a7",  // 1.26.70.3
    "fe42af0577971740c92ff18cd32978ef4287d824",  // 1.26.71.1
};

// Hex GNU build ID of the first loaded object whose path ends in `library`, or "" if not found.
inline std::string buildId(std::string_view library = "libminecraftpe.so") {
  struct Search {
    std::string_view library;
    std::string id;
  } search{library, {}};
  dl_iterate_phdr(
      [](dl_phdr_info *info, size_t, void *data) {
        auto &s = *static_cast<Search *>(data);
        const std::string_view name = info->dlpi_name ? info->dlpi_name : "";
        if (name.size() < s.library.size() || name.substr(name.size() - s.library.size()) != s.library) return 0;
        for (int i = 0; i < info->dlpi_phnum; ++i) {
          const auto &ph = info->dlpi_phdr[i];
          if (ph.p_type != PT_NOTE) continue;
          const char *p = reinterpret_cast<const char *>(info->dlpi_addr + ph.p_vaddr);
          const char *end = p + ph.p_memsz;
          while (p + sizeof(ElfW(Nhdr)) <= end) {
            const auto *note = reinterpret_cast<const ElfW(Nhdr) *>(p);
            const char *noteName = p + sizeof(*note);
            const char *desc = noteName + ((note->n_namesz + 3) & ~3u);
            if (desc + note->n_descsz > end) break;
            if (note->n_type == NT_GNU_BUILD_ID && note->n_namesz == 4 && !std::memcmp(noteName, "GNU", 4)) {
              static constexpr char hex[] = "0123456789abcdef";
              for (unsigned j = 0; j < note->n_descsz; ++j) {
                const auto byte = static_cast<unsigned char>(desc[j]);
                s.id += hex[byte >> 4];
                s.id += hex[byte & 15];
              }
              return 1;
            }
            p = desc + ((note->n_descsz + 3) & ~3u);
          }
        }
        return 1;
      },
      &search);
  return search.id;
}

enum class Build { Ok, Mismatch, Unknown };

// Unknown (ID not readable, e.g. a custom loader) is allowed: the exact-once signatures still guard.
// A readable, different ID means struct offsets may have moved, so callers must not install hooks.
inline Build checkBuild(std::string_view id) {
  if (id.empty()) return Build::Unknown;
  for (const auto known : kGameBuildIds)
    if (id == known) return Build::Ok;
  return Build::Mismatch;
}

inline const char *buildName(Build build) {
  return build == Build::Ok ? "ok" : build == Build::Mismatch ? "mismatch" : "unknown";
}

// Writes `text` to <dir>/<prefix>-YYYYmmdd-HHMMSS.txt in the first writable dir. Returns a menu-ready message.
inline std::string writeLog(std::string_view prefix, const std::string &text,
                            std::initializer_list<std::filesystem::path> dirs) {
  std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "-%Y%m%d-%H%M%S", &local);
  for (const auto &dir : dirs) {
    if (dir.empty()) continue;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    for (int i = 0; i < 100; ++i) {
      const auto path = dir / (std::string(prefix) + stamp + (i ? "-" + std::to_string(i) : "") + ".txt");
      FILE *out = std::fopen(path.c_str(), "wx");
      if (!out) {
        if (errno == EEXIST) continue;
        break;
      }
      const bool ok = std::fwrite(text.data(), 1, text.size(), out) == text.size();
      if (std::fclose(out) == 0 && ok) return "Saved " + path.string();
      std::remove(path.c_str());
      break;
    }
  }
  return "Could not save the log (no writable folder).";
}

// This game process's logcat (apps may read their own lines), capped so a long session can't exhaust RAM.
inline std::string processLog(size_t cap = 4u << 20) {
  std::string body;
  const std::string cmd = "logcat -d -v time --pid=" + std::to_string(getpid()) + " 2>&1";
  if (FILE *pipe = popen(cmd.c_str(), "r")) {
    char buf[16384];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), pipe)) > 0) {
      body.append(buf, n);
      if (body.size() > cap) body.erase(0, body.size() - cap);
    }
    pclose(pipe);
  }
  return body.empty() ? "(logcat unavailable)\n" : body;
}

// The launcher's own shared-storage folder is always writable; Download needs "All files access".
inline std::filesystem::path appStorageDir() {
  std::string pkg;
  std::getline(std::ifstream("/proc/self/cmdline"), pkg, '\0');
  pkg = pkg.substr(0, pkg.find(':'));
  return pkg.empty() ? std::filesystem::path{} : std::filesystem::path("/sdcard/Android/data") / pkg / "files";
}

}  // namespace modsupport
