# EA SPORTS FC 27 (`fc27`)

- **Engine**: Frostbite
- **Title ID**: `PPSA34015` (`01.000.004`)
- **Hook source**: Native PS5 Pro PSSR (`libScePsml_mfsr2`)
- **Target backends**: **QSSR** (`libScePsmlMfsr2b.prx`) on base PS5
- **Status**: Scaffold (`GAME_READY 0`) — executable signatures, Pro gates, sysmodule loader, and 7 PSML lifecycle stubs verified; awaiting dispatch hook wiring.

## Verified `01.000.004` Findings

- **eboot.bin**: Uncompressed fSELF, 330,649,646 bytes, SHA-256 `c69385a35d806a7d1e6f7d2b13669cddd147c6feb93d5c28ef55d24ba3d35c58`
- **PLT imports**:
  - `sceKernelUsleep` (`0xd82a570`)
  - `sceSysmoduleLoadModule` (`0xd82ab00`)
  - `sceKernelIsProsperoPro` (`0xd82b760`)
  - `sceKernelLoadStartModule` (`0xd82c580`)
- **Pro gates**: `0xa8cdbf7` (capability query) and `0xa8cdde8` (PSSR context creation)
- **PSML sysmodule load**: `0xa8cd2a8` (`sceSysmoduleLoadModule(0x137)`)
- **PSML lifecycle stubs**: `0xa8d6860`..`0xa8d68c0` (`initialize`, `shared_size`, `shared_create`, `shared_release`, `context_size`, `context_create`, `context_release`)
- **Free caves**: `.text` `0xd82ca80..0xd82f800`, RW `0x1121e800..0x1121f000`

## Remaining Porting Checklist

1. Locate the Frostbite PSML `dispatch` call site using the context handle stored at `[obj+0x20]` by `0xa8cd230`.
2. Add freestanding `qssr_device.c`, `build_device.py`, and `core.c` (mirroring `src/titles/cyberpunk2077/`).
3. Verify on base PS5 hardware and set `GAME_READY 1`.
