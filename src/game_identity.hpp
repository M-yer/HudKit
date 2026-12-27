#pragma once

#include <cstddef>
#include <cstdint>
#include <sys/uio.h>
#include <unistd.h>

namespace hudkit::game {

inline uintptr_t untag(const void *p) { return reinterpret_cast<uintptr_t>(p) & 0x00FFFFFFFFFFFFFFULL; }
inline uintptr_t untag(uintptr_t addr) { return addr & 0x00FFFFFFFFFFFFFFULL; }

inline bool readGameMemory(const void *address, void *out, size_t size) {
  if (!address || !out || size == 0) return false;
  iovec local{out, size};
  iovec remote{reinterpret_cast<void *>(untag(address)), size};
  return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
}

// Identifies polymorphic game objects by a verified vtable slot entry (RTTI is stripped in 1.26.70+).
struct VirtualIdentity {
  unsigned slot = 0;
  void *function = nullptr;

  bool matches(const void *object) const {
    const char *table = nullptr;
    void *entry = nullptr;
    return function && object && readGameMemory(object, &table, sizeof(table)) && table &&
           readGameMemory(table + slot, &entry, sizeof(entry)) && untag(entry) == untag(function);
  }
};

// Decodes an ARM64 `bl <imm26>` instruction at `pc`, returning the absolute target address or 0 if not a `bl`.
inline uintptr_t decodeArm64Bl(uintptr_t pc) {
  uint32_t insn = 0;
  if (!readGameMemory(reinterpret_cast<const void *>(pc), &insn, sizeof(insn))) return 0;
  if ((insn & 0xFC000000u) != 0x94000000u) return 0;
  int32_t imm26 = static_cast<int32_t>(insn & 0x03FFFFFFu);
  if (imm26 & (1 << 25)) imm26 -= (1 << 26);
  return pc + static_cast<intptr_t>(imm26) * 4;
}

}  // namespace hudkit::game
