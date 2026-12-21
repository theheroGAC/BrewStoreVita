# BrewStore for PS Vita

A homebrew store front-end for the PlayStation Vita that browses the
[Brewology](https://store.brewology.com/vita) catalog directly on the console.

Version 1.09 — built for PS Vita (`BREWSVITA`)

## Features

- **Discover Showcase**: Dedicated `Discover` hub from Home featuring a 5-pick Hero Spotlight card (latest hit, top downloads, game pick, utility/emulator pick, PSP/plugin spotlight) paired with a scrollable `Ultime uscite` grid showing real app icons and install/update badges.
- **Full Brewology Catalog**: Browse New, Apps, Games, Emulators, Plugins, and Dev categories with sorting, filtering (`READY VPK`, `NEEDS DATA`, `PLUGIN`, updates, installed status), favorites, screenshots viewer, and local/web search.
- **Separate PSP Catalog**: The `PSP` tile opens a dedicated PSP screen (New, Games, Apps, Emulators, Plugins, Tools) with `%d NEW` / `%d UPD` badges matching PS Vita. PSP lists and pages stay apart from PS Vita ones, and PSP `.pbp` / `.zip` packages install to `ux0:pspemu/PSP/GAME`. The `Update` pill compares the version inside the installed `EBOOT.PBP` with the catalog.
- **Full Touchscreen & Physical Controls**: Full front touchscreen support across every screen, header, footer, tab, list, and dialog (tap to open/select, drag to scroll, swipe left/right to turn pages/tabs) alongside full D-Pad, left stick, and button controls.
- **Resumable & Cancellable Background Downloads**: Download `.vpk`, `.pkg`, `.pbp`, and `.zip` files to `ux0:pkgs` with `.part` resume, automatic retries, pause/resume, direct background cancel from the header or `Downloads` (`DPAD_L` / `Cancel DL`), Download All queue mode, and persistent History with Retry/Install.
- **Anti-Standby & Free-Space Pre-Check**: Keeps Wi-Fi awake (`sceKernelPowerTick`) during active downloads/sync and estimates real `ux0:` space needed (package + extraction + promotion) before starting.
- **Night Mode (`After queue finishes`)**: Configure BrewStore in Settings to sleep automatically after finishing a queued batch, or smart-sleep / reboot if a plugin (`.skprx`/`.suprx`) was downloaded.
- **On-Console VPK & Data Installation**: Install VPKs on console with PromoterUtil (`head.bin` + `updater.vpk` self-updater support), optionally launch after install, or extract data archives to `ux0:data/`.
- **Smart Installed Version & Update Detection**: Scans `ux0:app` using `param.sfo`, version text/Lua files, and compressed/uncompressed FSELF `eboot.bin` binaries (`PT_LOAD` segments) to detect real versions (even when `param.sfo` reports `00.00` or `01.00`, such as VitaDB Downloader), plus manual catalog linking, app launching, dependency checks, and uninstall (`SQUARE`, or `TRIANGLE` to remove `ux0:data/<TITLE_ID>`).
- **Backup & SD2Vita Migration**: Export and restore favorites, queue, catalog links, and installed-app modlist via `ux0:data/BrewStore/backup.txt`.
- **Offline Index & Caching**: Background catalog sync every 30 minutes (configurable), HTML/icon/screenshot disk caches in `ux0:data/BrewStore/`, and SHA-256 verification.

- **Ignore updates, recent searches, PSP games**: DPAD Right on an app in Updates ignores/restores its update; search remembers your last 8 queries; .pbp or zipped EBOOT.PBP packages install to ux0:pspemu/PSP/GAME.
- **Diagnostics**: Settings > Network & SSL test, plus ux0:data/BrewStore/brewstore.log.

## Controls

| Input | Action |
| --- | --- |
| Touch (Front) | Tap cards, tabs, pills, footer hints, dialogs; drag to scroll; swipe left/right for pages/tabs |
| `X` | Open / Confirm / Download / Install |
| `O` | Back / Cancel / Clear filter |
| D-pad / Left stick | Navigate and scroll |
| `L` / `R` | Change page or tab |
| `TRI` | Add to queue / Filter / Refresh / Screenshots reload |
| `SQR` | Favorite / Delete / Uninstall / Backup |
| `SEL` | Sort / Screenshots / Settings (Home) / Clean up |
| `STA` | Search / Pause download / App actions / Queue all |
| `DPAD_L` / `DPAD_R` | Switch search source / Clear NEW / Toggle queue in lists |
| `STA` + `SEL` (hold 1s) | Exit BrewStore |

## Building

Requires [VitaSDK](https://vitasdk.org).

```sh
make
```

The output is `BrewStoreVita.vpk` in the project root.

## Credits

- **theheroGAC** — VPK installation method inspired by
  [Vita-VPKInstaller-Direct](https://github.com/theheroGAC/Vita-VPKInstaller-Direct)
  (ZIP extraction with libzip, FPKG `head.bin` generation, SCE PAF module and
  PromoterUtil).
- **Richard (Saber)** — original BrewStore project this port is based on.
- **Brewology** — the homebrew catalog and store data.
- **Poppins** font by Indian Type Foundry — SIL Open Font License 1.1.
- Built with [VitaSDK](https://vitasdk.org), vita2d, libcurl, libzip,
  libpng, libjpeg and freetype.
- Special thanks to the whole PlayStation Vita homebrew scene:
  **xerpi**, **TheFlow**, **Yasen718**, **xyz**, **GrapheneCt**,
  **Rinnegatamante**, **Sonicadvance1**, **TheHero** and all the developers
  whose tools, plugins and knowledge made homebrew on Vita possible.
