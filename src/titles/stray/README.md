# Stray (`stray`)

- **Engine**: Unreal Engine 4
- **Title ID**: `PPSA02101` (`01.002.000`)
- **Hook source**: UE4 TAAU (`r.TemporalAA.Upsampling` / `AddTemporalAAPass`)
- **Target backends**: **QSSR** (`libScePsmlMfsr2b.prx`). PSSR is unavailable.
- **Status**: Experimental (`GAME_READY 1`). A console crash has been reported. Keep `QSSR=Off` before launch while investigating.

## Verified `01.002.000` Findings
- **eboot.bin**: Uncompressed fSELF, 149,586,528 bytes, SHA-256 `24e0ba7dddf1537357b7eb1c61f477bb9d585d0164b932f7828c6dbd04afc676`
- **PLT imports**: `sceKernelAllocateMainDirectMemory` (`0x5829f90`), `sceKernelAllocateDirectMemory` (`0x5829db0`), `sceKernelReleaseDirectMemory` (`0x5829df0`), `sceKernelLoadStartModule` (`0x582a0e0`), `sceKernelUsleep` (`0x5829710`)
- **Free caves**: `.text` `0x582c600..0x582fc00` (~13.5 KiB), `.bss` `0x8012a00..0x8013000`
- **UE4 TAAU xrefs**: `r.TemporalAA.Upsampling` (`0x3f393a9`), `r.ScreenPercentage` (`0x3ef93d0`)

## Reading the 0.1.2 diagnostics

Use a fresh game process. The report layout changed and the host declines to attach to an existing hook. The log at `/data/OpenQSSR/payload.log` rotates twice. Preserve the current file and both older copies before restarting the payload.

| Log entry | What it establishes |
| --- | --- |
| `selected` | File inspection finished. The game has yet to call the loader. |
| `monitoring started`, `IDLE` | The host began polling. IDLE alone cannot confirm renderer entry. |
| `entered`, `dimensions-ok`, `settings-done`, `textures-ok` | The adapter reached each listed checkpoint at least once. |
| `load-begin`, `load-returned` | The loader was called or returned, respectively. The hexadecimal load result and module start output are logged separately. The start output is meaningful only when the loader ran module startup. |
| `context-ready`, `queued` | Context creation completed or a command was queued. Neither establishes successful GPU execution. |
| `dispatch-begin`, `dispatch-returned`, `post-done` | CPU dispatch and post-processing milestones. Check the error field for success. |
| `failed=` | Phase at failure, original return code, cleanup return code and link status. |
| `native fallback=` | First observed skip of this type. A resized output or insufficient existing command space uses native TAA. |

Checkpoints accumulate across frames. The host prints newly observed flags in a fixed order with elapsed time since monitoring began. A sudden shutdown can prevent the final sample from reaching disk. A missing checkpoint cannot by itself locate a fault.

[VI.QSSR issue 15](https://github.com/Clippy95/VI.QSSR/issues/15) reports a GTA VI loader error with both module hashes. That does not establish the same failure in Stray. The module verification policy is unchanged.
