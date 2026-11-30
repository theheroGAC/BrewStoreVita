# BrewStore for PS Vita

A homebrew store front-end for the PlayStation Vita that browses the
[Brewology](https://store.brewology.com/vita) catalog directly on the console.

Version 1.00

## Features

- Browse the full Brewology catalog: categories, search, pagination.
- Download `.vpk` / `.pkg` files straight to `ux0:pkgs`.
- Resumable downloads: interrupted files keep a `.part` copy and continue
  where they stopped. Automatic retries on network errors, HTTP 429 and 5xx.
- Cancel a download at any time with `X` or `O`.
- Install VPKs on the console using the Vita promoter (no PC needed), then
  launch the installed app directly.
- After a download you can choose: install and launch, install only, or keep
  the file in `ux0:pkgs`.
- Packages screen: browse downloaded files, install with `X`, delete with
  `SQR`, search the catalog with `TRI`.
- Plugins are downloaded only — they are never installed or launched.
- Installed-apps index and update comparison against the catalog.
- Favorites, download queue, screenshots viewer.
- SHA-256 verification when the store provides a hash.

## Controls

| Button | Action |
| --- | --- |
| X | Confirm / download / install |
| O | Back / cancel |
| D-pad / stick | Navigate |
| L / R | Change page |
| TRI | Add to queue / screenshots |
| SQR | Favorite / delete file |
| SEL | Sort / extra actions |
| START + SELECT | Exit |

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
