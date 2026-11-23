# Slop Follower Framework (SFF) — requirements and credits

## Requirements

| Mod | Why | Notes |
|---|---|---|
| SKSE64 (Skyrim Script Extender), by ianpatt, behippo, purple pizza and the SKSE team | Loads the plugin | Use the build for your game version |
| Address Library for SKSE Plugins, by meh321 | Game addresses on every runtime | For the 1.7.x build, use the Address Library release that covers 1.7 (the V5 database) |
| PapyrusUtil SE, by exiledviper and meh321 | Package overrides that drive follow, wait and the horse behaviour | Needs a version that supports your runtime |
| SKSE Menu Framework, by Thiago099 | All of SFF's windows (settings, follower pages, activation menu, HUD layout editor) | Needs a version that supports your runtime |

Which download to use:
- `SFF-<version>.zip` is for Skyrim SE 1.5.97 and AE 1.6.x.
- `SFF-<version>-1.7.zip` is for Skyrim 1.7.x.

Both use the same `SFF.esp`, which is ESL-flagged.

## Credits

- **Bethesda Game Studios**: Skyrim. SFF reuses vanilla records such as `PlayerFollowerPackage`, the vanilla combat styles and the stable horses. Its riding follow package, `SFF_FollowPlayerRiding`, is a copy of `PlayerFollowerPackage` with "Ride Horse?" switched on.
- **SKSE team**: SKSE64.
- **meh321**: Address Library for SKSE Plugins, and co-author of PapyrusUtil SE.
- **exiledviper**: PapyrusUtil.
- **Thiago099**: SKSE Menu Framework. SFF ships its `SKSEMenuFramework.h` API header.
- **CommonLibSSE**: the original library is by Ryan McKenzie. The SE/AE build uses CharmedBaryon's CommonLibSSE-NG. The 1.7.x build uses alandtse's CommonLibSSE-NG 16.10, which is licensed GPL-3.0-or-later and included as `extern/clib17.zip` in the source archive.
- **SkyUI team**: SFF's HUD bar instance names and meter behaviour come from the vanilla interface sources they reconstructed (github.com/Mardoxx/skyrimui).
- **UESP** (en.uesp.net): reference for combat style, aggression and confidence values.
- **Libraries**: spdlog (Gabi Melman), {fmt} (Victor Zverovich), rapidcsv (Kristofer Berggren), DirectXTK and DirectXMath (Microsoft, 1.7.x build only), and Dear ImGui (Omar Cornut), whose API the SKSE Menu Framework header mirrors.

## Licences

Both downloads include `SKSE/Plugins/SFF_Licenses/`. It holds `THIRD-PARTY-NOTICES.txt`, which lists every bundled component with its licence and what it's used for, plus each component's full licence text. The source archives contain the same files under `licenses/`.

- **SE/AE build:** every bundled component is MIT or BSD-3-Clause. The obligation is to include their notices, which the build does.
- **1.7.x build:** it links alandtse's CommonLibSSE-NG 16.10, which is GPL-3.0-or-later with modding exceptions (see `EXCEPTIONS.md`). That build as a whole is therefore distributed under GPL-3.0-or-later (`SFF-1.7-LICENSE.txt`). Its source archive is the complete corresponding source: SFF's code and build scripts, the CommonLibSSE-NG 16.10 source, and the exact source of every statically linked library (`extern/thirdparty-src/`).
