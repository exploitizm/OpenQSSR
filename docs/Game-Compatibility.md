# OpenQSSR Game Compatibility

This document tracks PS5 games that are **implemented in OpenQSSR**, **compatible candidates for future plugins**, or **already ship with native QSSR**.

To be compatible with OpenQSSR, a game must already include a temporal upscaling or temporal AA pass that provides **jittered color, depth, and motion vectors** — specifically **PSSR**, **AMD FSR 2 / 3 / 4**, **UE5 TSR**, or **TAA / TAAU**.

### Legend

- **Implemented**:
  - **Yes** — Working QSSR hook implemented.
  - **Experimental** — Hook implemented (off by default), undergoing hardware verification.
  - **Scaffold** — Title IDs and/or executable offsets identified; renderer hook not yet active.
  - **No** — Not yet implemented (candidate for future support).
  - **Not Needed** — Game already ships with native QSSR on base PS5.

---

## 1. Implemented / In Progress

| Game | Engine | Implemented | Original Upscaling Method | Runs QSSR Natively | Runs PSSR Natively | Notes |
| :--- | :--- | :---: | :--- | :---: | :---: | :--- |
| **Grand Theft Auto VI** | RAGE | **Yes** | TAA (Base) / PSSR (Pro) | No | Yes | `01.003.001`, `01.002.001` (`PPSA01547`, `PPSA38500`) |
| **Stray** | Unreal Engine 4.27 | **Experimental** | UE4 TAAU | No | No | `01.002.000` (`PPSA02101`, `PPSA02100`); QSSR + experimental Pro PSSR |
| **Stellar Blade** | Unreal Engine 4.27 | **Experimental** | UE4 TAAU / PSSR (Pro patch) | No | Yes (newer patches) | `01.014.001` (`PPSA13196`–`PPSA13198`); QSSR + experimental Pro PSSR |
| **Cyberpunk 2077: Ultimate Edition** | REDengine 4 | **Experimental** | FSR 2.1 (Base) / PSSR (Pro) | No | Yes | `02.310.100` (`PPSA03974`–`PPSA04029`); hooks native PSSR → QSSR |
| **EA SPORTS FC 27** | Frostbite | **Experimental** | FSR 3 (Base, inferred) / PSSR (Pro) | No | Yes | `01.000.004` (`PPSA34015`); hooks native PSSR → QSSR. Not yet run on a console |

---

## 2. Candidate Titles — Native PSSR → QSSR on Base PS5

Games that already implement PS5 Pro **PSSR** (`libScePsml_mfsr2`) are the most straightforward targets for base-PS5 QSSR because they already prepare PSML-compatible AGC textures and dispatch parameters.

| Game | Engine | Implemented | Original Upscaling Method | Runs QSSR Natively | Runs PSSR Natively | Notes |
| :--- | :--- | :---: | :--- | :---: | :---: | :--- |
| **007: First Light** | Glacier | No | Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Alan Wake 2** | Northlight | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | High benefit in base PS5 Performance mode |
| **Ark: Survival Ascended** | Unreal Engine 5 | No | UE5 TSR / FSR (Base) / PSSR (Pro) | No | Yes | — |
| **Assassin's Creed Mirage** | Anvil | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Assassin's Creed Shadows** | Anvil | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Astro Bot** | Proprietary (Team Asobi) | No | TAA / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Avatar: Frontiers of Pandora** | Snowdrop | No | FSR 2/3 (Base) / PSSR (Pro) | No | Yes | — |
| **Baldur's Gate 3** | Divinity 4.0 | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Black Myth: Wukong** | Unreal Engine 5 | No | UE5 TSR / FSR 3 (Base) / PSSR (Pro) | No | Yes | — |
| **Call of Duty: Black Ops 6** | IW 9.0 | No | FSR / Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Call of Duty: Black Ops 7** | IW 9.0 | No | FSR / Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Control: Ultimate Edition** | Northlight | No | Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Crimson Desert** | BlackSpace Engine | No | Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Dead Island 2** | Unreal Engine 4 | No | UE4 TAAU / FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Death Stranding 2: On the Beach** | Decima | No | Temporal / Checkerboard (Base) / PSSR (Pro) | No | Yes | — |
| **Demon's Souls** | Bluepoint Engine | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Diablo IV** | Proprietary (Blizzard) | No | FSR 2 / TAA (Base) / PSSR (Pro) | No | Yes | — |
| **Dragon Age: The Veilguard** | Frostbite | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | PSML frame layout compatibility with FC 27 is unverified |
| **Dragon's Dogma II** | RE Engine | No | Interlaced / Checkerboard (Base) / PSSR (Pro) | No | Yes | — |
| **Dying Light 2: Stay Human** | C-Engine | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **EA Sports College Football** | Frostbite | No | TAA / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **EA Sports FC 25 / FC 26** | Frostbite | No | TAA / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **F1 24 / F1 25** | EGO Engine | No | TAA / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Final Fantasy VII Rebirth** | Unreal Engine 4 | No | UE4 TAAU (Base) / PSSR (Pro) | No | Yes | `01.050`+ / `01.080` Pro patch |
| **God of War Ragnarök** | Proprietary (Santa Monica) | No | TAA / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Gran Turismo 7** | Proprietary (Polyphony) | No | Native / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Helldivers 2** | Autodesk Stingray | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | PSSR added in Pro update |
| **Hogwarts Legacy** | Unreal Engine 4 | No | UE4 TAAU / FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Horizon Forbidden West** | Decima | No | Temporal / Checkerboard (Base) / PSSR (Pro) | No | Yes | — |
| **Horizon Zero Dawn Remastered** | Decima | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Kingdom Come: Deliverance II** | CryEngine | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Lies of P** | Unreal Engine 4 | No | UE4 TAAU / FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Madden NFL 25 / Madden NFL 26** | Frostbite | No | TAA / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Marvel's Spider-Man Remastered** | Insomniac Engine | No | Temporal Injection (Base) / PSSR (Pro) | No | Yes | — |
| **Marvel's Spider-Man: Miles Morales** | Insomniac Engine | No | Temporal Injection (Base) / PSSR (Pro) | No | Yes | — |
| **Metal Gear Solid Δ: Snake Eater** | Unreal Engine 5 | No | UE5 TSR (Base) / PSSR (Pro) | No | Yes | — |
| **Monster Hunter Wilds** | RE Engine | No | FSR 1/2 (Base) / PSSR (Pro) | No | Yes | — |
| **NBA 2K25 / NBA 2K26** | EcoMOTION | No | TAA (Base) / PSSR (Pro) | No | Yes | — |
| **Nioh 3** | Katana Engine | No | Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Ratchet & Clank: Rift Apart** | Insomniac Engine | No | Temporal Injection (Base) / PSSR (Pro) | No | Yes | — |
| **Resident Evil 4** | RE Engine | No | FSR 1/2 / Interlaced (Base) / PSSR (Pro) | No | Yes | — |
| **Resident Evil Requiem** | RE Engine | No | Temporal (Base) / PSSR (Pro) | No | Yes | — |
| **Resident Evil Village** | RE Engine | No | Checkerboard / Interlaced (Base) / PSSR (Pro) | No | Yes | — |
| **Rise of the Ronin** | Katana Engine | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Silent Hill 2** | Unreal Engine 5 | No | UE5 TSR / FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Silent Hill f** | Unreal Engine 5 | No | UE5 TSR (Base) / PSSR (Pro) | No | Yes | — |
| **Star Wars Jedi: Survivor** | Unreal Engine 4 | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **Star Wars Outlaws** | Snowdrop | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | — |
| **The Crew Motorfest** | Ivory Tower Babel | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **The Last of Us Part I** | Naughty Dog Engine | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **The Last of Us Part II Remastered** | Naughty Dog Engine | No | Temporal / DRS (Base) / PSSR (Pro) | No | Yes | — |
| **Warhammer 40,000: Space Marine 2** | Swarm Engine | No | FSR 2 (Base) / PSSR (Pro) | No | Yes | — |

---

## 3. Candidate Titles — FSR 2/3, UE5 TSR, or UE4 TAAU → QSSR & PSSR

Games without native PSSR or QSSR can target **both** QSSR (base PS5) and PSSR (PS5 Pro) by hooking their FSR 2/3, UE5 TSR, or UE4 TAAU pass.

| Game | Engine | Implemented | Original Upscaling Method | Runs QSSR Natively | Runs PSSR Natively | Notes |
| :--- | :--- | :---: | :--- | :---: | :---: | :--- |
| **Clair Obscur: Expedition 33** | Unreal Engine 5 | No | UE5 TSR | No | No | — |
| **Days Gone (PS5)** | Unreal Engine 4 | No | Checkerboard / UE4 TAAU | No | No | — |
| **Final Fantasy XVI** | Proprietary (Creative Studio III) | No | FSR 1 / Temporal | No | No | No native PSSR patch; strong candidate if motion vectors are exposed |
| **Fortnite** | Unreal Engine 5 | No | UE5 TSR | No | No | Online-only (not practical for homebrew) |
| **Immortals of Aveum** | Unreal Engine 5 | No | UE5 TSR / FSR 2 & FSR 3 | No | No | First PS5 game with FSR 3 |
| **Lords of the Fallen (2023)** | Unreal Engine 5 | No | UE5 TSR / FSR 2 | No | No | — |
| **Remnant II** | Unreal Engine 5 | No | UE5 TSR / FSR 2 | No | No | — |
| **Returnal** | Unreal Engine 4 | No | Checkerboard + UE4 TAAU | No | No | — |
| **S.T.A.L.K.E.R. 2: Heart of Chornobyl** | Unreal Engine 5 | No | UE5 TSR | No | No | — |
| **Senua's Saga: Hellblade II** | Unreal Engine 5 | No | UE5 TSR | No | No | — |
| **Tekken 8** | Unreal Engine 5 | No | UE5 TSR / FSR 2 | No | No | — |
| **The Callisto Protocol** | Unreal Engine 4 | No | UE4 TAAU / FSR 2 | No | No | — |
| **The Witcher 3: Wild Hunt (Next-Gen)** | REDengine 3 | No | FSR 2.1 | No | No | Prime FSR 2 → QSSR / PSSR candidate |
| **Until Dawn (Remake)** | Unreal Engine 5 | No | UE5 TSR / FSR 2 | No | No | Original remake has no native PSSR |

---

## 4. Games That Already Run QSSR Natively

These titles ship with Sony's **QSSR** natively on base PS5 and do not require OpenQSSR for QSSR upscaling.

| Game | Engine | Implemented | Original Upscaling Method | Runs QSSR Natively | Runs PSSR Natively | Notes |
| :--- | :--- | :---: | :--- | :---: | :---: | :--- |
| **ARC Raiders** | Unreal Engine 5 | Not Needed | UE5 TSR → QSSR (announced) | **Planned** | Yes | Native QSSR announced by developers |
| **Control Resonant** | Northlight | Not Needed | QSSR (Base) / PSSR (Pro) | **Yes** | Yes | Native QSSR since patch `01.500.100` |
| **Ghost of Yōtei** | Sucker Punch Engine | Not Needed | QSSR (Base) / PSSR (Pro) | **Yes** | Yes | Native QSSR toggle since patch `2.0` |
| **Hell Let Loose: Vietnam** | Unreal Engine 5 | Not Needed | QSSR (Base) / PSSR (Pro) | **Yes** | Yes | Native QSSR since patch `1.7.1` |
| **Marvel's Spider-Man 2** | Insomniac Engine | Not Needed | Temporal Injection → QSSR (Base) / PSSR (Pro) | **Yes** | Yes | Native QSSR added in patch `1.006.000` |
| **Marvel's Wolverine** | Insomniac Engine | Not Needed | QSSR (Base) / PSSR (Pro) | **Yes** | Yes | Native QSSR since patch `1.002.000` |
| **No Man's Sky** | Proprietary (Hello Games) | Not Needed | FSR 2 → QSSR (Base) / PSSR (Pro) | **Yes** | Yes | Native QSSR added in version `7.16` |
| **The Finals** | Unreal Engine 5 | Not Needed | UE5 TSR → QSSR (announced) | **Planned** | Yes | Native QSSR announced by developers |

---

## Contributing

Have a decrypted `eboot.bin` for a candidate title or want to add/correct a game entry? Open an issue or PR with the game's Title ID (`PPSAxxxxx`), version, engine, and native upscaling method.
