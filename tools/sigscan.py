#!/usr/bin/env python3
"""Verify every byte signature in src/game.hpp matches exactly once in libminecraftpe.so.

Checks GNU build ID against src/mod_support.hpp, verifies hooked functions stay unique when
their first 16 bytes are wildcarded (tail16), and cross-checks BL and struct-offset anchors
for both 1.26.70.3 and 1.26.71.1.

Usage: python3 tools/sigscan.py src/game.hpp <libminecraftpe.so> [more libs...]
"""
import mmap
import re
import struct
import sys
from pathlib import Path

TAIL_CHECK_SIGS = {"Layout", "RenderTree", "DrawCustom", "BarBounds", "BarHit", "BarTap", "TouchMode", "PadBounds", "SafeArea",
                    "TouchButton", "TouchFeed"}

if len(sys.argv) < 3:
    sys.exit("Usage: sigscan.py <game.hpp> <libminecraftpe.so> [more libs...]")

header_path = Path(sys.argv[1])
lib_paths = [Path(p) for p in sys.argv[2:]]

src = header_path.read_text()
sigs = {}
for m in re.finditer(r'constexpr const char \*(\w+)\s*=\s*((?:\s*"[^"]*")+);', src):
    sigs[m.group(1)] = " ".join(re.findall(r'"([^"]*)"', m.group(2))).split()

if set(sigs) != TAIL_CHECK_SIGS | {"PushMatrix", "PopMatrixEnd"}:
    sys.exit(f"Unexpected or missing HUD signatures in {header_path}")

support_path = header_path.with_name("mod_support.hpp")
known_ids = set(re.findall(r'"([0-9a-f]{40})"', support_path.read_text())) if support_path.exists() else set()


def read_build_id(data):
    phoff = struct.unpack_from("<Q", data, 32)[0]
    entsize, count = struct.unpack_from("<HH", data, 54)
    for i in range(count):
        p_type, _, offset, _, _, size, _, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + i * entsize)
        if p_type != 4:  # PT_NOTE
            continue
        note = data[offset:offset + size]
        marker = struct.pack("<III4s", 4, 20, 3, b"GNU\0")
        pos = note.find(marker)
        if pos != -1:
            return note[pos + 16:pos + 36].hex()
    return ""


def scan(data, tokens):
    pat = re.compile(
        b"".join(b"." if t == "?" else re.escape(bytes([int(t, 16)])) for t in tokens),
        re.S,
    )
    hits = []
    pos = 0
    while (match := pat.search(data, pos)) is not None:
        hits.append(match.start())
        pos = match.start() + 1
        if len(hits) >= 3:
            break
    return hits


def decode_bl(data, pc):
    w = struct.unpack_from("<I", data, pc)[0]
    if (w & 0xFC000000) != 0x94000000:
        return None
    imm = w & 0x03FFFFFF
    if imm & (1 << 25):
        imm -= 1 << 26
    return pc + imm * 4


def check_anchors(data, build_id, resolved):
    old = build_id == 'c49cfa3e05869104c8915406b8865945b9d9c8a7'
    build = 'oldBuild' if old else 'newBuild'
    values = re.search(r'Tables\s+' + build + r'\{([^}]+)\}', src)
    layout, custom, *renderers, sprite, label = [int(s, 0) for s in values[1].split(',')]
    errors = []

    def expect(label, got, expected):
        if got != expected:
            errors.append(f"{label}: expected {expected:#x}, got {got!r}")

    def word(pc, expected):
        expect(f"insn at {pc:#x}", struct.unpack_from("<I", data, pc)[0], expected)

    def call(pc, insn):
        target = decode_bl(data, pc)
        if target is None or not 0 <= target <= len(data) - 4:
            errors.append(f"invalid BL at {pc:#x}")
        else:
            word(target, insn)

    expect('layout RVA', resolved['Layout'], layout)
    call(layout + 0x4a0, 0xa940a40a)  # root pair at manager+8
    call(layout + 0x544, 0x91024000)  # children +90
    call(layout + 0xb54, 0x91008000)  # name +20
    call(resolved['DrawCustom'] + 0x24, 0xf9400400)  # component owner +8
    word(resolved['PushMatrix'] + 0x7c, 0xa9002274)
    pop = resolved['PopMatrixEnd'] - 0x98
    word(pop, 0xa9be7bfd)
    word(pop + 0x4c, 0xf9001669)
    word(resolved['BarBounds'] + 0xd8, 0x1e269000)  # 20
    word(resolved['BarBounds'] + 0x194, 0x2d570660)  # cached area
    word(resolved['BarHit'] + 0x3c, 0x79c10675)
    word(resolved['BarHit'] + 0x84, 0x11016908)
    word(resolved['BarTap'] + 0x54, 0x79c10676)
    word(resolved['BarTap'] + 0x208, 0xd364fd13)
    pad = resolved['PadBounds']
    expect('pad safe area call', decode_bl(data, pad + 0x54), resolved['SafeArea'])
    for offset, option in [(0xec, 0x2a2), (0x120, 0x2a3), (0x154, 0x2a4)]:
        word(pad + offset, 0x52800001 | (option << 5))

    # Check vtable address points against the ELF64 relative relocations. This
    # avoids trusting the data-section delta between the two builds.
    expected = ([0x8d420e8, 0x8d453b4, 0x8dc7cf8, 0x8dc8940, 0x8dc5110, 0x8dc5bf8, 0x8dc4e68]
                if old else [0x8d677a8, 0x8d6aa74, 0x8ded3b8, 0x8dee000, 0x8dea7d0, 0x8deb2b8, 0x8dea528])
    slots = {vt + 0x88: fn for vt, fn in zip(renderers, expected, strict=True)}
    slots[custom] = 0x8dd24b4 if old else 0x8df7b74
    slots[sprite] = 0x8d70ddc if old else 0x8d9649c
    slots[label] = 0x8d745dc if old else 0x8d99c9c
    # Both button implementations share slot +30. Also check the downstream
    # look consumer and the dispatcher's per-ID carry of the exclusion byte.
    button = resolved['TouchButton']
    slot = 0x13ff8610 if old else 0x1401f798
    slots[slot] = slots[slot + 0xa0] = button
    slots[slot + 0xf0] = button + 0xe2c  # look
    slots[slot + 0x190] = button + 0x13598  # touch dispatcher
    word(button + 0x94, 0xa9406ab9)   # input begin/end
    word(button + 0xa4, 0xb9410298)   # owner +100
    word(button + 0x1b4, 0x29407338)  # pointer ID and phase
    word(button + 0x1d4, 0xb9401728)  # available +14
    word(button + 0x200, 0x39446688)  # hold outside +119
    word(button + 0x22c, 0x9100614a)  # stride 18
    word(button + 0x260, 0xb940c281)  # binding +c0
    word(button + 0x280, 0xb9010288)  # commit owner
    word(button + 0x2d0, 0xb900173f)  # consume +14
    for offset, load in [(0x1474, 0x394046c8), (0x16b4, 0x394046e8)]:
        word(button + offset, load)  # +11
        word(button + offset + 4, 0x3707fe88)  # skip excluded
    word(button + 0xedc, 0xb940de77)  # look owner +dc
    call(button + 0xf60, 0x6dbd23e9)  # delta calculation
    word(button + 0x1950, 0x1e203920)
    word(button + 0x1990, 0x1e213901)
    call(button + 0xefbc, 0xaa0003e8)  # binding hash
    word(button + 0xf498, 0xb900c2f8)  # store binding +c0
    word(button + 0x199e8, 0x5293b8a0)  # FNV offset basis
    word(button + 0x199f4, 0x72b02380)
    word(button + 0x19a0c, 0x5280326a)  # FNV prime
    word(button + 0x19a10, 0x72a0200a)
    word(button + 0x1364c, 0x39404729)  # save +11
    word(button + 0x13730, 0x39004515)  # restore +11
    word(button + 0x137c4, 0x53020915)  # saved bit 2
    word(button + 0x1382c, 0x0a20019c)  # phase = 1 & ~down
    word(button + 0x13934, 0xf9401908)  # dispatch via +30
    word(0x8d70dc4 if old else 0x8d96484, 0x3940a268)  # sprite resource string
    word(0x8d9f80c if old else 0x8dc4ecc, 0xbd013e80)  # font_scale_factor
    shoff = struct.unpack_from("<Q", data, 40)[0]
    size, count = struct.unpack_from("<HH", data, 58)
    for i in range(count):
        section = shoff + i * size
        if struct.unpack_from("<I", data, section + 4)[0] != 4:  # SHT_RELA
            continue
        offset, length = struct.unpack_from("<QQ", data, section + 24)
        for pos in range(offset, offset + length, 24):
            addr, kind, target = struct.unpack_from("<QQq", data, pos)
            if addr in slots and kind == 1027:  # R_AARCH64_RELATIVE
                expect(f"vtable {addr:#x}", target, slots.pop(addr))
    if slots:
        errors.append(f"missing vtable relocations {list(map(hex, slots))}")

    # The unhooked native point test and dirty-position update must agree.
    hit = 0x8d69a88 if old else 0x8d8f148
    word(hit + 0x28, 0xbd401261)
    word(hit + 0x34, 0xbd404262)
    update = 0x8d87838 if old else 0x8dacef8
    word(update + 0x98, 0x2d470660)
    word(update + 0xb0, 0x2d020660)
    for error in errors:
        print("FAIL", error)
    print("HUD layout, render, matrix, touch and vtable anchors", "FAIL" if errors else "OK")
    return not errors


def check_lib(lib_path):
    print(f"=== {lib_path} ===")
    failed = False
    resolved = {}
    with lib_path.open("rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        try:
            build_id = read_build_id(data)
            id_ok = build_id in known_ids
            print(f"GNU build ID: {build_id or '(none)'} [{'OK' if id_ok else 'FAIL'}]")
            failed |= not id_ok

            for name, toks in sigs.items():
                hits = scan(data, toks)
                ok = len(hits) == 1
                status = "OK" if ok else "FAIL"
                addr_str = f"0x{hits[0]:x}" if hits else "-"
                extra = ""
                if ok:
                    resolved[name] = hits[0]
                else:
                    failed = True

                if name in TAIL_CHECK_SIGS:
                    thits = [h - 16 for h in scan(data, toks[16:])]
                    tok = len(thits) == 1 and (not ok or thits[0] == hits[0])
                    extra = f" | tail16={len(thits)} {'0x%x' % thits[0] if thits else '-'} ({'OK' if tok else 'FAIL'})"
                    if not tok:
                        failed = True

                print(f"{name:22s} {len(hits)} {addr_str:12s} [{status}]{extra}")

            if not failed:
                failed |= not check_anchors(data, build_id, resolved)
        finally:
            data.close()
    return not failed


all_ok = True
for path in lib_paths:
    all_ok &= check_lib(path)

if not all_ok:
    sys.exit("\nSIGSCAN FAILED: one or more checks failed.")
print(f"\nALL {len(sigs)} SIGNATURES AND ANCHORS MATCHED EXACTLY ONCE.")
