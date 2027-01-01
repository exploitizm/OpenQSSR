"""Compile the freestanding QSSR device adapter for EA SPORTS FC 27 (PPSA34015)."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess

here = Path(__file__).resolve().parent
src_root = here.parents[1]
obj_root = src_root / "obj" / "fc27"

VERSIONS = {
    "01.000.004": dict(
        elf_hash="c69385a35d806a7d1e6f7d2b13669cddd147c6feb93d5c28ef55d24ba3d35c58",
        text_foff=0x6ccf0,
        text_size=0xd82ca0c,
        code=0xd82ca80,
        limit=0xd82f800,
        syms=dict(
            fc_state_slot=0x12f52810,
            fc_map_flexible=0xd82b790,
            fc_load_module=0xd82c580,
        ),
        # (va, original bytes, "call" or "jmp", target); a longer original is padded with a nop
        sites=[
            (0xd164489, "83b8c001000002", "call", "fc_mode_hook"),
            (0xa8cdbf7, "e864dbf502", "call", "fc_available"),
            (0xa8cdde8, "e873d9f502", "call", "fc_available"),
            (0xa8cd2a8, "e853d8f502", "call", "fc_load_psml"),
            (0xa8d6860, "e91b3ff502", "jmp", "fc_load_psml"),
            (0xa8d6870, "e92b3ff502", "jmp", "fc_shared_size"),
            (0xa8d6880, "e92b3ff502", "jmp", "fc_shared_create"),
            (0xa8d6890, "e92b3ff502", "jmp", "fc_shared_release"),
            (0xa8d68a0, "e9eb3ef502", "jmp", "fc_context_size"),
            (0xa8d68b0, "e91b3ff502", "jmp", "fc_context_create"),
            (0xa8d68c0, "e91b3ff502", "jmp", "fc_context_release"),
        ],
        render_hash="62b6180f5fe3ffb0a1f27f27e623f652d19d5371b0a2187c89fc4b23d1e73fb4",
        render_text_foff=0x17f0,
        render_bytes=[
            (0xd0, "554889e5415741564154534883ec204c"),
            (0xb060e, "e8bdfaf4ff"),
        ],
    ),
}


def read_checked(path, digest, what):
    data = Path(path).read_bytes()
    actual = hashlib.sha256(data).hexdigest()
    if actual != digest:
        raise ValueError(f"Unexpected FC 27 {what} SHA-256: {actual}")
    return data


def check_bytes(data, foff, items, what):
    for va, orig in items:
        actual = data[foff + va:foff + va + len(orig)]
        if actual != orig:
            raise ValueError(f"FC 27 {what} site {va:#x} mismatch: got {actual.hex()}, expected {orig.hex()}")


def build_version(ver, spec, elf_path=None, render_path=None):
    work = obj_root / ver
    work.mkdir(parents=True, exist_ok=True)
    code, limit = spec["code"], spec["limit"]

    # .text is execute-only: .rodata or .data in the blob would fault, so keep them out of .text and
    # let the section count below reject them.
    ld_lines = [
        "ENTRY(fc_mode_hook)",
        "SECTIONS {",
        f"  . = {code:#x};",
        "  .text : { *(.entry) *(.text*) }",
        "  .rodata : { *(.rodata*) *(.data*) *(.bss*) }",
        "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }",
        "}",
    ]
    ld_lines += [f"{name} = {addr:#x};" for name, addr in spec["syms"].items()]
    (work / "qssr.ld").write_text("\n".join(ld_lines) + "\n")

    cc = os.environ.get("QSSR_CLANG", "clang")
    ld = os.environ.get("QSSR_LD", "ld.lld.exe" if os.name == "nt" else "ld.lld")
    subprocess.run([
        cc, "-target", "x86_64-unknown-none-elf", "-Oz", "-Wall", "-Wextra", "-Werror",
        "-ffreestanding", "-fpie", "-fvisibility=hidden", "-mno-red-zone", "-fno-builtin",
        "-fno-stack-protector", "-fno-asynchronous-unwind-tables", "-fno-jump-tables",
        "-mno-sse", "-mno-avx",
        "-I", src_root, "-I", here,
        "-c", here / "qssr_device.c", "-o", work / "qssr.o",
    ], check=True)
    subprocess.run([
        ld, "-m", "elf_x86_64", "-T", work / "qssr.ld", "-o", work / "qssr.elf", work / "qssr.o",
    ], check=True)

    elf = (work / "qssr.elf").read_bytes()
    entry, _, sh = struct.unpack_from("<QQQ", elf, 24)
    stride, count = struct.unpack_from("<HH", elf, 58)
    sections = [struct.unpack_from("<IIQQQQIIQQ", elf, sh + i * stride) for i in range(count)]

    def sec_data(s):
        return elf[s[4]:s[4] + s[5]]

    alloc_secs = [s for s in sections if (s[2] & 2) and s[5]]
    if len(alloc_secs) != 1:
        raise ValueError(f"FC 27 device code must be .text only, got {len(alloc_secs)} sections")
    section = alloc_secs[0]
    blob = sec_data(section)
    if entry != code or section[3] != code or code + len(blob) > limit:
        raise ValueError(f"Unexpected device placement: entry={entry:#x} addr={section[3]:#x} len={len(blob):#x}")

    symtab, = [s for s in sections if s[1] == 2]
    names = sec_data(sections[symtab[6]])
    symbols = {
        names[n:names.index(0, n)].decode(): v
        for n, _, _, _, v, _ in struct.iter_unpack("<IBBHQQ", sec_data(symtab))
    }

    routes = []
    for va, orig, kind, sym in spec["sites"]:
        orig = bytes.fromhex(orig)
        new = (b"\xe8" if kind == "call" else b"\xe9") + struct.pack("<i", symbols[sym] - (va + 5))
        new += {0: b"", 2: b"\x66\x90"}[len(orig) - 5]
        routes.append((va, orig, new))

    if elf_path is not None:
        data = read_checked(elf_path, spec["elf_hash"], "eboot.bin")
        check_bytes(data, spec["text_foff"], [(va, orig) for va, orig, _ in routes], "eboot.bin")
    if render_path is not None:
        data = read_checked(render_path, spec["render_hash"], "render module")
        check_bytes(data, spec["render_text_foff"],
                    [(va, bytes.fromhex(b)) for va, b in spec["render_bytes"]], "render module")

    hdr = [
        "/* Generated by src/titles/fc27/build_device.py */",
        "#pragma once",
        "#include <stdint.h>",
        f"#define FC27_DEVICE_DISPATCH {symbols['fc_dispatch']:#x}u",
        f"static const uint8_t fc27_device_code[{len(blob)}] = {{"
        + ",".join(str(b) for b in blob) + "};",
        "struct fc27_route { uint32_t site; uint8_t size, before[8], after[8]; };",
        f"static const struct fc27_route fc27_routes[{len(routes)}] = {{",
    ]
    for va, orig, new in routes:
        b_arr = ",".join(str(x) for x in orig.ljust(8, b"\x00"))
        a_arr = ",".join(str(x) for x in new.ljust(8, b"\x00"))
        hdr.append(f"  {{{va:#x}, {len(orig)}, {{{b_arr}}}, {{{a_arr}}}}},")
    hdr.append("};")
    (work / "fc27_device.h").write_text("\n".join(hdr) + "\n")
    print(f"fc27 {ver}: {len(routes)} sites, device blob {len(blob)} bytes @ {code:#x}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("eboot", nargs="?", type=Path, help="optional local eboot.bin to verify")
    p.add_argument("--render-module", type=Path, help="optional local Engine.Render.Core2.PlatformPs5.prx to verify")
    args = p.parse_args()
    for ver, spec in VERSIONS.items():
        build_version(ver, spec, args.eboot, args.render_module)


if __name__ == "__main__":
    main()
