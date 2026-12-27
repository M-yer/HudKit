#include "mod_support.hpp"

#include <cassert>
#include <iostream>

int main() {
  using namespace modsupport;
  // The game lib is absent on the host: unknown, never a false mismatch.
  assert(buildId().empty());
  assert(checkBuild(buildId()) == Build::Unknown);
  for (const auto id : kGameBuildIds) assert(checkBuild(id) == Build::Ok);
  assert(checkBuild("0123") == Build::Mismatch);
  // A real loaded object yields a 40-char SHA-1 build ID (Fedora glibc carries one).
  const auto libc = buildId("libc.so.6");
  assert(libc.size() == 40 && checkBuild(libc) == Build::Mismatch);

  const auto root = std::filesystem::temp_directory_path() / ("modsupport-" + std::to_string(getpid()));
  const auto blocked = root / "file";
  std::filesystem::create_directories(root);
  std::ofstream(blocked) << "x";  // A file where a dir is expected: first target unwritable.
  const auto first = writeLog("Mod-log", "hello", {blocked / "sub", root / "ok"});
  assert(first.rfind("Saved " + (root / "ok").string(), 0) == 0);
  const auto second = writeLog("Mod-log", "again", {root / "ok"});
  assert(second != first && second.rfind("Saved ", 0) == 0);  // Same second: suffixed name, no overwrite.
  std::ifstream in(first.substr(6));
  std::string text;
  assert(std::getline(in, text) && text == "hello");
  assert(writeLog("Mod-log", "x", {blocked / "sub"}).rfind("Could not", 0) == 0);
  std::filesystem::remove_all(root);  // In TMPDIR: remove_all can stall on the NTFS project drive.
  std::cout << "mod_support tests passed (build gate, log export fallback, no overwrite)\n";
}
