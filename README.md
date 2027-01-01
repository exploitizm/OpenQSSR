# OpenQSSR

A multi-title PS5 homebrew payload for **QSSR (Quick Spectral Super Resolution)** upscaling, managed through a built-in Web UI.

> [!NOTE]
> OpenQSSR requires a jailbroken PS5 and dumped game copies. Unmodified PSN and retail copies are unsupported. PS5 Pro PSSR injection is experimental and unverified on Pro hardware.

Target games must already include one of: **PSSR** (for adding base-PS5 QSSR), **FSR 2 / 3 / 4**, **RS / TSR**, or **TAA / TAAU**.

## Supported Titles

| Title | Title IDs | Native Source | Target Backends | Status |
| :--- | :--- | :--- | :--- | :--- |
| **Grand Theft Auto VI** | `PPSA01547`, `PPSA38500` | PSSR | QSSR (`01.003.001`, `01.002.001`) | Ready |
| **Stray** | `PPSA02101`, `PPSA02100` | UE4 TAAU (`01.002.000`) | QSSR, PSSR (PS5 Pro) | Experimental, off by default |
| **Stellar Blade** | `PPSA13196`–`PPSA13198` | UE4 TAAU (`01.014.001`) | QSSR, PSSR (PS5 Pro) | Experimental, off by default |
| **EA SPORTS FC 27** | `PPSA34015` | PSSR (`01.000.004`) | QSSR | Experimental, untested on hardware, off by default |
| **Cyberpunk 2077: Ultimate Edition** | `PPSA03974`, `PPSA03975`, `PPSA04027`, `PPSA04029` | FSR 2.1 | QSSR, PSSR | Scaffold |

See [docs/Game-Compatibility.md](docs/Game-Compatibility.md) for the full compatibility list and candidate PS5 titles.

## Setup

1. Place `libScePsmlMfsr2b.prx` (not included — retail SELF or fake-signed fSELF) in `/data/OpenQSSR/` or `/data/QSSR/`.
2. Load `OpenQSSR.elf` before launching a supported game.
3. Open `http://<ps5-ip>:8090` in a browser on your local network to enable and configure upscaling per game.

Logs and per-title settings (`<slug>.txt`) are stored in `/data/OpenQSSR/`.

## Web UI & Launch Behavior

- The dashboard listens on port `8090` without authentication — use it only on a trusted local network.
- All titles default to **Off**. A title must have a valid saved **On** setting before launch; otherwise OpenQSSR skips executable identification and leaves the game untouched.
- Changes saved while a game is running hot-reload live where supported (e.g. toggling QSSR, sharpness, or UE4 `r.ScreenPercentage`). Turning QSSR **Off** mid-session leaves the installed hook in place until the game closes; restart the game to fully detach.
- Scaffold titles are read-only in the Web UI until their renderer hooks are ready.

## Module Compatibility

OpenQSSR was tested with version **1.1** of `libScePsmlMfsr2b.prx`:

- **SHA-256**: `3e038374368d196c9bc42cc0167e80a63f29d4413d7110e4233b3bfb3ae25a18`

Other builds (including fake-signed fSELF modules) are accepted if all eight required PSML exports pass validation, with a one-time warning per game launch.

**Backported games**: OpenQSSR automatically checks the running game's `sce_module/libc.prx` SDK version against `libScePsmlMfsr2b.prx`. If the game is backported to an older SDK than the PRX (which would otherwise fail with `0x80020063` / `ESDKVERSION`), OpenQSSR generates a per-title SDK-matched copy in `/data/OpenQSSR/psml_<title_id>.prx` while leaving your original PRX untouched.

## Architecture

- `src/main.c` — Unified daemon watching all registered titles in `src/titles/registry.h`.
- `src/common/` — Process enumeration, safe `mdbg`/direct-map executable identification, physical memory R/W, per-game config persistence, logging, and the port-8090 HTTP Web UI.
- `src/backends/` — Shared PSML SELF/fSELF PRX verifier, QSSR (`libScePsmlMfsr2b`) ABI types, UE4 texture descriptor validation, and PSSR backend interfaces.
- `src/titles/<slug>/` — Self-contained per-game plugins (`title.c`, `core.c`, per-version `builds/<ver>/`, and freestanding device adapters).

## Building

Requires Clang/LLD with `x86_64-sie-ps5` support, Python 3, and the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk):

```bash
python3 -B build.py --sdk-dir /path/to/ps5-payload-sdk --crt-dir /path/to/sdk --allow-sdk-rev
```

You can optionally verify generated patch sites against local decrypted `eboot.bin` dumps (`--gta6-elf`, `--stray-elf`, `--stellar-blade-elf`, `--cyberpunk-elf`, `--fc27-elf`), and the FC 27 render module with `--fc27-render-module`.

To run the host test suite (config persistence, launch gate, Web UI handlers, and UE4 texture validation):

```bash
sh tests/run.sh
```

## License

[GPL-3.0](LICENSE) · [Third-Party Notices](THIRD_PARTY_NOTICES.md)
