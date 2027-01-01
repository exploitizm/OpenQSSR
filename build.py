"""Build OpenQSSR.elf for PS5."""
import argparse
from pathlib import Path
import os
import subprocess
import sys
from tools.elf_check import elf_info

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "src"
OBJ = SRC / "obj"
GTA6_VERSIONS = ("01.003.001", "01.002.001")
STRAY_VERSIONS = ("01.002.000",)
SB_VERSIONS = ("01.014.001",)
CP77_VERSIONS = ("02.310.100",)
FC27_VERSIONS = ("01.000.004",)
SDK_REV = "dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0"
LD = os.environ.get("QSSR_LD", "ld.lld.exe" if os.name == "nt" else "ld.lld")
CC = os.environ.get("QSSR_CLANG", "clang")


def run(*cmd):
    subprocess.run(cmd, check=True, cwd=ROOT)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--gta6-elf", type=Path, help="optionally verify a local GTA VI eboot.bin")
    p.add_argument("--stray-elf", type=Path, help="optionally verify a local Stray eboot.bin")
    p.add_argument("--stellar-blade-elf", type=Path, help="optionally verify a local Stellar Blade eboot.bin")
    p.add_argument("--cyberpunk-elf", type=Path, help="optionally verify a local Cyberpunk 2077 eboot.bin")
    p.add_argument("--fc27-elf", type=Path, help="optionally verify a local EA SPORTS FC 27 eboot.bin")
    p.add_argument("--fc27-render-module", type=Path,
                   help="optionally verify a local EA SPORTS FC 27 Engine.Render.Core2.PlatformPs5.prx")
    p.add_argument("--tools", type=Path, default=ROOT / ".tools",
                   help="directory containing sdk and ps5-payload-sdk")
    p.add_argument("--sdk-dir", type=Path, help="ps5-payload-sdk directory (overrides --tools)")
    p.add_argument("--crt-dir", type=Path, help="sdk source directory containing crt/ (overrides --tools)")
    p.add_argument("--allow-sdk-rev", action="store_true", help="skip exact SDK git revision check")
    p.add_argument("--debug", action="store_true")
    p.add_argument("--live-input", action="store_true", help="Experimental live input resize (GTA VI)")
    args = p.parse_args()

    sdk = (args.sdk_dir or (args.tools / "ps5-payload-sdk")).resolve()
    source = (args.crt_dir or (args.tools / "sdk")).resolve()
    if not args.allow_sdk_rev:
        rev = subprocess.check_output(["git", "-c", "safe.directory=" + source.as_posix(),
                                       "-C", source, "rev-parse", "HEAD"], text=True).strip()
        if rev != SDK_REV:
            raise ValueError("Expected PS5 payload SDK " + SDK_REV)

    switches, macros = [], []
    for flag, name, on in [("--debug", "DEBUG", args.debug), ("--live-input", "LIVE_INPUT", args.live_input)]:
        if on:
            switches.append(flag)
            macros.append("-DVI_QSSR_" + name)

    # 1. Build per-title freestanding device blobs
    gta6_cmd = [sys.executable, "-B", SRC / "titles/gta6/build_device.py", *switches]
    if args.gta6_elf:
        gta6_cmd.append(args.gta6_elf.resolve())
    run(*gta6_cmd)

    stray_cmd = [sys.executable, "-B", SRC / "titles/stray/build_device.py"]
    if args.stray_elf:
        stray_cmd.append(args.stray_elf.resolve())
    run(*stray_cmd)

    sb_cmd = [sys.executable, "-B", SRC / "titles/stellar_blade/build_device.py"]
    if args.stellar_blade_elf:
        sb_cmd.append(args.stellar_blade_elf.resolve())
    run(*sb_cmd)

    cp_cmd = [sys.executable, "-B", SRC / "titles/cyberpunk2077/build_device.py"]
    if args.cyberpunk_elf:
        cp_cmd.append(args.cyberpunk_elf.resolve())
    run(*cp_cmd)

    fc_cmd = [sys.executable, "-B", SRC / "titles/fc27/build_device.py"]
    if args.fc27_elf:
        fc_cmd.append(args.fc27_elf.resolve())
    if args.fc27_render_module:
        fc_cmd += ["--render-module", args.fc27_render_module.resolve()]
    run(*fc_cmd)

    # 2. Build PS5 payload CRT
    OBJ.mkdir(parents=True, exist_ok=True)
    flags = "-target x86_64-sie-ps5 -fvisibility-nodllstorageclass=default -fno-plt -fno-stack-protector".split()
    objs = []
    for name in ("crt syscall klog nid kernel rtld rtld_so rtld_sprx rtld_payload rtld_dlfcn "
                 "mdbg patch kernel_procio kernel_iommu _start").split():
        asm = name == "_start"
        src_file = source / "crt" / (name + (".S" if asm else ".c"))
        if name == "kernel_iommu" and not src_file.exists():
            continue
        o = OBJ / (name + ".o")
        run(CC, *flags, "-ffreestanding", "-fno-builtin", "-nostdlib", "-fPIC", "-Wall", "-Werror",
            "-fms-extensions", "-Wno-microsoft-anon-tag", "-O1", *(["-masm=intel"] if asm else []),
            "-c", src_file, "-o", o)
        objs.append(o)
    run(LD, "-m", "elf_x86_64", "-r", "-o", OBJ / "crt1.o", *objs)

    # 3. Compile shared runtime + BearSSL + registered title plugins
    ssl = ROOT / "third_party/bearssl"
    common_cflags = [*flags, "-isysroot", sdk, "-isystem", sdk / "target/include", "-femulated-tls",
                     "-I", SRC, "-I", ssl / "inc", "-I", ssl / "src",
                     "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra", "-Werror", "-O2", *macros]
    units = []
    for src, name in [
        (SRC / "main.c", "main.o"),
        (SRC / "common/config.c", "config.o"),
        (SRC / "common/webui.c", "webui.o"),
        (ssl / "src/hash/sha2small.c", "sha2small.o"),
        (ssl / "src/codec/dec32be.c", "dec32be.o"),
        (ssl / "src/codec/enc32be.c", "enc32be.o"),
        (SRC / "titles/gta6/title.c", "title_gta6.o"),
        (SRC / "titles/fc27/title.c", "title_fc27.o"),
        (SRC / "titles/cyberpunk2077/title.c", "title_cyberpunk2077.o"),
        (SRC / "titles/stray/title.c", "title_stray.o"),
        (SRC / "titles/stellar_blade/title.c", "title_stellar_blade.o"),
    ]:
        out = OBJ / name
        run(CC, *common_cflags, "-c", src, "-o", out)
        units.append(out)

    # 4. Compile GTA VI & Stray per-version cores
    for ver in GTA6_VERSIONS:
        out = OBJ / f"gta6_core_{ver.replace('.', '')}.o"
        run(CC, *common_cflags, "-I", SRC / "titles/gta6",
            "-I", SRC / "titles/gta6/builds" / ver, "-I", OBJ / "gta6" / ver,
            "-c", SRC / "titles/gta6/core.c", "-o", out)
        units.append(out)

    for ver in STRAY_VERSIONS:
        out = OBJ / f"stray_core_{ver.replace('.', '')}.o"
        run(CC, *common_cflags, "-I", SRC / "titles/stray",
            "-I", SRC / "titles/stray/builds" / ver, "-I", OBJ / "stray" / ver,
            "-c", SRC / "titles/stray/core.c", "-o", out)
        units.append(out)

    for ver in SB_VERSIONS:
        out = OBJ / f"sb_core_{ver.replace('.', '')}.o"
        run(CC, *common_cflags, "-I", SRC / "titles/stellar_blade",
            "-I", SRC / "titles/stellar_blade/builds" / ver, "-I", OBJ / "stellar_blade" / ver,
            "-c", SRC / "titles/stellar_blade/core.c", "-o", out)
        units.append(out)

    for ver in CP77_VERSIONS:
        out = OBJ / f"cp77_core_{ver.replace('.', '')}.o"
        run(CC, *common_cflags, "-I", SRC / "titles/cyberpunk2077",
            "-I", SRC / "titles/cyberpunk2077/builds" / ver, "-I", OBJ / "cyberpunk2077" / ver,
            "-c", SRC / "titles/cyberpunk2077/core.c", "-o", out)
        units.append(out)

    for ver in FC27_VERSIONS:
        out = OBJ / f"fc27_core_{ver.replace('.', '')}.o"
        run(CC, *common_cflags, "-I", SRC / "titles/fc27",
            "-I", SRC / "titles/fc27/builds" / ver, "-I", OBJ / "fc27" / ver,
            "-c", SRC / "titles/fc27/core.c", "-o", out)
        units.append(out)

    # 5. Link unified PS5 payload ELF
    output = ROOT / "out" / ("OpenQSSR" + "".join(switches).replace("--", "-") + ".elf")
    output.parent.mkdir(exist_ok=True)
    run(LD, "-m", "elf_x86_64", "-pie", "-T", sdk / "ldscripts/elf_x86_64.x", "--eh-frame-hdr",
        "-z", "max-page-size=0x4000", "-mllvm", "-emulated-tls", "-L", sdk / "target/lib", "-lc",
        *units, OBJ / "crt1.o", "-lkernel_web", "-lSceLibcInternal", "-lSceNet", "--hash-style=gnu",
        "--gc-sections", "-o", output)

    layout, deps, _ = elf_info(output)
    if layout != [7, 6, 6] or deps != ["libkernel_web.sprx", "libSceLibcInternal.sprx", "libSceNet.sprx"]:
        raise ValueError((layout, deps))
    image = output.read_bytes()
    for marker in (b"OpenQSSR.elf", b"/data/OpenQSSR/libScePsmlMfsr2b.prx",
                   b"01.003.001", b"01.002.001", b"PPSA34015", b"PPSA03974", b"PPSA02101", b"PPSA13197"):
        if marker not in image:
            raise ValueError("Missing expected marker " + repr(marker))
    print(output, output.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
