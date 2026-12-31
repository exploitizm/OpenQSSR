"""Compile the freestanding QSSR device adapter for Cyberpunk 2077 (PPSA03974)."""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys

here = Path(__file__).resolve().parent
src_root = here.parents[1]
obj_root = src_root / "obj" / "cyberpunk2077"

VERSIONS = {
    "02.310.100": dict(
        elf_hash="a5ef391c2fe08ac7e0c167e57eb58fa2a4424e43a87aa0ff73cda1cc18528f72",
        text_foff=0x37230,
        text_size=0x6cd773c,
        code=0x6cd7780,
        limit=0x6cd7f80,
        state=0xa118280,
        syms=dict(
            cp_usleep=0x6cd3a90,
            cp_load_module=0x6cd4690,
        ),
        # Sites: (va, expected_orig_bytes, target_sym_or_raw_patch)
        pro_check=(0x6488255, bytes.fromhex("833d8449fd010b"), bytes.fromhex("31c09090909090")),
        sysmod_call=(0x648828f, bytes.fromhex("e83cc18400"), "cp_load_psml"),
        stubs=[
            (0x0081320, bytes.fromhex("e9fb48c506"), "cp_initialize"),
            (0x0081330, bytes.fromhex("e9fb48c506"), "cp_shared_size"),
            (0x0081340, bytes.fromhex("e9fb48c506"), "cp_shared_create"),
            (0x0081350, bytes.fromhex("e9fb48c506"), "cp_shared_release"),
            (0x0081360, bytes.fromhex("e9fb48c506"), "cp_context_size"),
            (0x0081370, bytes.fromhex("e9fb48c506"), "cp_context_create"),
            (0x0081380, bytes.fromhex("e9fb48c506"), "cp_context_release"),
            (0x0081390, bytes.fromhex("554889e541"), "cp_dispatch"),
        ],
    ),
}


def build_version(ver, spec, elf_path=None):
    text = None
    if elf_path is not None:
        data = Path(elf_path).read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if digest != spec["elf_hash"]:
            raise ValueError(f"Unexpected Cyberpunk 2077 eboot.bin SHA-256: {digest}")
        text = memoryview(data)[spec["text_foff"]:spec["text_foff"] + spec["text_size"]]

    work = obj_root / ver
    work.mkdir(parents=True, exist_ok=True)
    code, limit, state = spec["code"], spec["limit"], spec["state"]

    ld_lines = [
        "ENTRY(cp_load_psml)",
        "SECTIONS {",
        f"  . = {code:#x};",
        "  .text : { *(.entry) *(.text*) *(.rodata*) }",
        "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.bss*) *(.data*) }",
        "}",
        f"cp = {state:#x};",
    ]
    for name, addr in spec["syms"].items():
        ld_lines.append(f"{name} = {addr:#x};")
    (work / "qssr.ld").write_text("\n".join(ld_lines) + "\n")

    cc = os.environ.get("QSSR_CLANG", "clang")
    ld = os.environ.get("QSSR_LD", "ld.lld.exe" if os.name == "nt" else "ld.lld")
    game_dir = here / "builds" / ver

    subprocess.run([
        cc, "-target", "x86_64-unknown-none-elf", "-Oz", "-Wall", "-Wextra", "-Werror",
        "-ffreestanding", "-fpie", "-fvisibility=hidden", "-mno-red-zone", "-fno-builtin",
        "-fno-stack-protector", "-fno-asynchronous-unwind-tables", "-fno-jump-tables",
        "-mno-sse", "-mno-avx",
        "-I", src_root, "-I", here, "-I", game_dir, "-I", work,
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
        raise ValueError(f"Expected 1 alloc section in CP2077 device ELF, got {len(alloc_secs)}")
    section = alloc_secs[0]
    blob = sec_data(section)
    if entry != code or section[3] != code or code + len(blob) > limit:
        raise ValueError(f"Unexpected device placement: entry={entry:#x} addr={section[3]:#x} len={len(blob):#x} limit={limit:#x}")

    symtab, = [s for s in sections if s[1] == 2]
    names = sec_data(sections[symtab[6]])
    symbols = {
        names[n:names.index(0, n)].decode(): v
        for n, _, _, _, v, _ in struct.iter_unpack("<IBBHQQ", sec_data(symtab))
    }

    routes = []
    # 1. Pro check bypass
    va, orig, new = spec["pro_check"]
    routes.append((va, orig, new))
    # 2. sceSysmoduleLoadModule(0x137) -> call cp_load_psml
    va, orig, sym = spec["sysmod_call"]
    routes.append((va, orig, b"\xe8" + struct.pack("<i", symbols[sym] - (va + 5))))
    # 3. 8 PSML stubs -> jmp cp_*
    for va, orig, sym in spec["stubs"]:
        routes.append((va, orig, b"\xe9" + struct.pack("<i", symbols[sym] - (va + 5))))

    if text is not None:
        for va, orig, _ in routes:
            actual = bytes(text[va:va + len(orig)])
            if actual != orig:
                raise ValueError(f"CP2077 site {va:#x} mismatch: got {actual.hex()}, expected {orig.hex()}")

    hdr = [
        "/* Generated by src/titles/cyberpunk2077/build_device.py */",
        "#pragma once",
        "#include <stdint.h>",
        f"static const uint8_t cp_device_code[{len(blob)}] = {{"
        + ",".join(str(b) for b in blob) + "};",
        "struct cp_route { uint32_t site; uint8_t size, before[8], after[8]; };",
        f"static const struct cp_route cp_routes[{len(routes)}] = {{",
    ]
    for va, orig, new in routes:
        b_arr = ",".join(str(x) for x in orig.ljust(8, b"\x00"))
        a_arr = ",".join(str(x) for x in new.ljust(8, b"\x00"))
        hdr.append(f"  {{{va:#x}, {len(orig)}, {{{b_arr}}}, {{{a_arr}}}}},")
    hdr.append("};")
    (work / "cp_device.h").write_text("\n".join(hdr) + "\n")
    print(f"cyberpunk2077 {ver}: {len(routes)} sites, device blob {len(blob)} bytes @ {code:#x}")


def main():
    elf_path = sys.argv[1] if len(sys.argv) > 1 else None
    for ver, spec in VERSIONS.items():
        build_version(ver, spec, elf_path)


if __name__ == "__main__":
    main()
