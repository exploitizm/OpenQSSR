# Cyberpunk 2077: Ultimate Edition (`cyberpunk2077`)

- **Engine**: REDengine 4
- **Hook source**: AMD FSR 2.1 (statically linked in `eboot.bin`)
- **Target backends**: **QSSR** (`libScePsmlMfsr2b.prx`) on base PS5, **PSSR** on PS5 Pro
- **Status**: Scaffold (`GAME_READY 0`) — awaiting decrypted `eboot.bin` analysis.

## Porting Checklist
1. Extract 3 unpatched 16-byte code signatures into `builds/<ver>/build.h`.
2. Locate `ffxFsr2ContextCreate` / `ffxFsr2ContextDispatch` (and REDengine's AGC wrapper) in `eboot.bin`.
3. Map `FfxFsr2DispatchDescription` (4 AGC texture descriptors, jitter, clip planes, reset, MV scale, exposure, command buffer) to `struct qs_frame` / `struct pssr_frame_inputs`.
4. Locate REDengine 4's direct-memory graphics pool reservation to carve out the PSML context budget.
5. Verify dynamic resolution scaling (DRS) behavior with PSML (or add optional DRS clamp/lock).
6. Set `GAME_READY 1`.
