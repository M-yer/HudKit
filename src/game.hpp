#pragma once
#include <array>
#include <cstdint>

namespace hudkit::game {
// PROVEN on the two arm64 ELFs only. See tools/sigscan.py.
struct Tables {
  uintptr_t layout, custom, hearts, hunger, armor, air, bar, slots, cooldown, sprite, label;
};
inline constexpr Tables oldBuild{0x923c50c, 0x13a63c18, 0x13a5e090, 0x13a5e1e0, 0x13a630c8,
                                 0x13a63170, 0x13a62e18, 0x13a62ed0, 0x13a62d60, 0x13a60218, 0x13a60350};
inline constexpr Tables newBuild{0x9261bac, 0x13a8ad50, 0x13a851c8, 0x13a85318, 0x13a8a200,
                                 0x13a8a2a8, 0x13a89f50, 0x13a8a008, 0x13a89e98, 0x13a87350, 0x13a87488};

struct Area { float left, right, top, bottom; }; // AAPCS64 homogeneous float aggregate
struct Vec { float x, y; };
using LayoutFn = void (*)(void *, int, int);
using DrawFn = void (*)(void *, void *, void *, int);
using FeedFn = void (*)(char button, char down, short x, short y, int id);
using TextFn = void (*)(void *label, void *context);
using BarFn = Area (*)(void *, const Area *);
using CheckFn = bool (*)(void *);
using ModeFn = int (*)(void *);
using AreaFn = Area (*)(void *);
using ButtonFn = void (*)(void *, void *, void *, int);

namespace sig {
inline constexpr const char *TouchFeed =
    "FF C3 01 D1 FD 7B 01 A9 FC 6F 02 A9 FA 67 03 A9 F8 5F 04 A9 F6 57 05 A9 F4 4F 06 A9 FD 43 00 91 "
    "? ? ? ? ? ? ? ? 9F 2C 00 71 28 25 40 A9 6A 01 80 52 8A 30 8A 1A 9F 00 00 71 F4 03 03 2A F5 03 02 2A "
    "F3 03 01 2A 9A B0 8A 1A 1F 01 09 EB F6 03 00 2A 42 01 00 54 15 01 00 79 1B 51 00 91 14 05 00 79 1F 05 00 B9 "
    "16 21 00 39 13 25 00 39 1A 0D 00 B9 1F 41 00 39";
inline constexpr const char *TouchButton =
    "FF 03 02 D1 FD 7B 02 A9 FC 6F 03 A9 FA 67 04 A9 F8 5F 05 A9 F6 57 06 A9 "
    "F4 4F 07 A9 FD 83 00 91 56 D0 3B D5 F4 03 00 AA C8 16 40 F9 A8 83 1F F8 "
    "00 40 40 F9 A0 12 00 B4 08 00 40 F9 F5 03 02 AA F3 03 01 AA 08 19 40 F9 "
    "00 01 3F D6 E0 11 00 36 80 1A 40 F9 97 12 43 39 9F 12 03 39 E0 13 00 B4";
inline constexpr const char *Layout =
    "EA 0F 18 FC E9 23 01 6D FD 7B 02 A9 FC 6F 03 A9 FA 67 04 A9 F8 5F 05 A9 "
    "F6 57 06 A9 F4 4F 07 A9 FD 83 00 91 FF 83 34 D1 56 D0 3B D5 F3 03 00 AA "
    "F4 03 02 2A C8 16 40 F9 F5 03 01 2A A8 03 1D F8 00 20 40 F9";
inline constexpr const char *RenderTree =
    "EC 0F 17 FC EB 2B 01 6D E9 23 02 6D FD 7B 03 A9 FC 6F 04 A9 FA 67 05 A9 F8 5F 06 A9 F6 57 07 A9 F4 4F 08 A9 "
    "FD C3 00 91 FF C3 08 D1 48 D0 3B D5 F3 03 00 AA E8 07 00 F9 08 15 40 F9 A8 83 1B F8 00 B0 41 F9 E1 23 00 F9";
inline constexpr const char *DrawCustom =
    "FD 7B BD A9 F6 57 01 A9 F4 4F 02 A9 FD 03 00 91 15 10 40 F9 15 02 00 B4 "
    "F3 03 03 2A F4 03 02 AA F6 03 01 AA E0 4F FE 97 A8 02 40 F9 E3 03 00 AA "
    "E0 03 15 AA E1 03 16 AA E2 03 14 AA 05 19 40 F9 E4 03 13 2A F4 4F 42 A9";
inline constexpr const char *PushMatrix =
    "FD 7B BE A9 F4 4F 01 A9 FD 03 00 91 F3 03 08 AA 08 14 40 F9 F4 03 00 AA "
    "29 00 80 52 09 00 01 39 61 00 00 36 88 1A 00 F9 89 E2 00 39 89 12 40 F9 "
    "8A 06 40 F9 E0 03 14 AA 08 01 09 8B 08 05 00 D1 09 FD 43 D3";
inline constexpr const char *PopMatrixEnd =
    "1F 7C 00 A9 F4 4F 41 A9 FD 7B C2 A8 C0 03 5F D6 08 04 40 F9 1F 01 01 EB "
    "A0 00 00 54 21 00 41 AD 22 0C 40 AD 01 01 01 AD 02 0D 00 AD C0 03 5F D6";
inline constexpr const char *BarBounds =
    "FF 83 02 D1 EC 13 00 FD EB 2B 03 6D E9 23 04 6D FD 7B 05 A9 FA 67 06 A9 "
    "F8 5F 07 A9 F6 57 08 A9 F4 4F 09 A9 FD 43 01 91 58 D0 3B D5 F3 03 00 AA "
    "F5 03 01 AA 08 17 40 F9 E8 0F 00 F9 00 50 40 F9 08 00 40 F9 08 49 44 F9 "
    "00 01 3F D6";
inline constexpr const char *BarHit =
    "FD 7B BD A9 F5 0B 00 F9 F4 4F 02 A9 FD 03 00 91 F3 03 00 AA 00 50 40 F9 "
    "08 00 40 F9 08 ED 41 F9 00 01 3F D6 C0 00 00 36 60 52 40 F9 08 00 40 F9 "
    "08 E9 41 F9 00 01 3F D6 C0 03 00 36 75 06 C1 79 74 0A C1 79 60 E2 02 91 "
    "A0 02 22 1E";
inline constexpr const char *BarTap =
    "FF 43 01 D1 FD 7B 02 A9 F6 57 03 A9 F4 4F 04 A9 FD 83 00 91 54 D0 3B D5 "
    "F3 03 00 AA 88 16 40 F9 A8 83 1F F8 00 50 40 F9 08 00 40 F9 08 ED 41 F9 "
    "00 01 3F D6 C0 00 00 36 60 52 40 F9 08 00 40 F9 08 E9 41 F9 00 01 3F D6 "
    "A0 0B 00 36 68 1E 42 39 68 0B 00 34 76 06 C1 79";
inline constexpr const char *TouchMode =
    "FD 7B BE A9 F3 0B 00 F9 FD 03 00 91 08 00 40 F9 61 02 80 52 F3 03 00 AA "
    "08 09 40 F9 00 01 3F D6 ? ? ? ? 20 01 00 36 68 02 40 F9 E0 03 13 AA "
    "81 00 80 52 08 09 40 F9 00 01 3F D6 F3 0B 40 F9 FD 7B C2 A8 ? ? ? ? "
    "40 00 80 52 F3 0B 40 F9 FD 7B C2 A8 C0 03 5F D6";
inline constexpr const char *PadBounds =
    "FF C3 01 D1 EA 1B 00 FD E9 A3 03 6D FD FB 04 A9 F5 2F 00 F9 F4 4F 06 A9 "
    "FD 23 01 91 55 D0 3B D5 F3 03 00 AA A8 16 40 F9 A8 03 1E F8 00 5C 40 F9 "
    "08 00 40 F9 09 F9 42 F9 E8 03 00 91 20 01 3F D6 E8 03 40 F9 68 0C 00 B4 "
    "08 01 40 39";
inline constexpr const char *SafeArea =
    "FF 83 01 D1 EA 13 00 FD E9 23 03 6D FD 7B 04 A9 F4 4F 05 A9 FD 03 01 91 "
    "54 D0 3B D5 F3 03 00 AA 88 16 40 F9 E8 0F 00 F9 00 50 40 F9 68 26 49 2D "
    "08 00 40 F9 08 55 42 F9 00 01 3F D6 08 00 40 F9 C1 1F 80 52 08 09 40 F9";
} // namespace sig
} // namespace hudkit::game
