# EA SPORTS FC 27 (`fc27`)

- **Engine**: Frostbite
- **Title ID**: `PPSA34015` (`01.000.004`)
- **Hook source**: Native PS5 Pro PSSR (`libScePsml`, first-generation `scePsmlMfsr*1100` API)
- **Target backend**: **QSSR** (`libScePsmlMfsr2b.prx`) on base PS5. A PS5 Pro is left untouched.
- **Status**: Experimental, off by default. It builds, its hook sites match the binaries below, and its device code passes host tests. **It has not run on a console yet.**

## Binaries

| File | SHA-256 |
|---|---|
| `eboot.bin` | `c69385a35d806a7d1e6f7d2b13669cddd147c6feb93d5c28ef55d24ba3d35c58` |
| `Engine.Render.Core2.PlatformPs5.prx` | `62b6180f5fe3ffb0a1f27f27e623f652d19d5371b0a2187c89fc4b23d1e73fb4` |

To check the hook sites against local copies:

```bash
python3 -B src/titles/fc27/build_device.py eboot.bin --render-module Engine.Render.Core2.PlatformPs5.prx
```

## How it works

1. **Mode selection** (`0xd164489`). Runs for every view just before the game reads its upscaler mode. Once 2b is initialized, FSR 3 (`0x8xx`) becomes the PSSR mode of the same quality (`0x7xx`). Other modes are logged and left alone.
2. **Availability and lifecycle.** The two Pro checks the PSSR code uses, the PSML sysmodule load and the seven lifecycle stubs go to `qssr_device.c`. It translates the parameters to 2b.
3. **Dispatch.** `eboot.bin` only records frames. `Engine.Render.Core2.PlatformPs5.prx` replays them (opcode `0x3e`, handler `0xb03d0`) and calls its PSSR packet wrapper at `0xd0`. `core.c` finds the loaded module, checks its bytes and points the wrapper at `fc_dispatch`.

If 2b cannot be loaded, linked or initialized, the game stays on FSR 3. If creating a context fails, or eight frames in a row fail, the mode hook returns the game to FSR 3 until it is restarted.

### Memory

- Code goes in the `.text` cave `0xd82ca80..0xd82f800`. That segment is execute-only, so the build rejects device code that contains `.rodata`.
- State is a 16 KiB flexible-memory page, published through the game's PSSR shared handle (`0x12f52810`). The free space at `0x1121e720..0x11220000` is in the RELRO segment and is not used.

## Dispatch parameters

| PSSR v1 | Content | 2b |
|---|---|---|
| `+0x00`, `+0x08` | Output, color | `+0x00`, `+0x08` |
| `+0x10` | Motion vectors | `+0x10` |
| `+0x20` | Depth | `+0x18` |
| `+0x28`, `+0x30` | Exposure, mask | Not passed; auto-exposure is used |
| `+0x64` | Pre-exposure | `+0x30` |
| `+0xe8`, `+0xec` | Near, far | `+0x5c`, `+0x60`, finite and ordered |
| `+0xf0`, `+0xf8` | Render size, offset | `+0x3c`, `+0x34` |
| `+0x100` | Jitter, render pixels | `+0x44` |
| `+0x108`, `+0x110` | Motion scale, offset | `+0x4c`, `+0x54` |
| `+0x11c` | Reset | `+0x64` |
| `+0x120` bit 15 | Reversed depth | `+0x68` bit 0 |

## To confirm on hardware

- **Upscaler on base PS5.** FSR 3 is inferred: the mode comes from configuration data outside these binaries. The log line `game selects upscaler mode` shows the real one. If it is not `0x8xx` with `aa 2`, the hook does nothing.
- **Memory.** A 4K 2b context needs about 163 MB. The game reserves memory differently on a Pro, so a base PS5 may not have room. Error `0xfffffffc` in the log means the allocation never succeeded.
- **Picture.** Ghosting or smearing would point to the motion-vector sign or scale, shimmering to the jitter sign, and halos around players to the reversed-depth flag.
- **Fallback.** Check that the game returns to FSR 3 cleanly after a forced failure.
