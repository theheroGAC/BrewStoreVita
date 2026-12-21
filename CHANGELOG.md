# Changelog

## 1.09

### Added
- **Discover showcase screen (`SCR_DISCOVER`)**: Added a new `Discover` Home tile (`ICON_DISCOVER` vector compass icon) opening a curated storefront with a 5-slot Hero Spotlight banner (`New Spotlight`, `Most Popular`, `Game Pick`, `Essential Pick`, `PSP Spotlight` / `Plugin & Dev`, switchable via `L`/`R`, swipe, or tap dots, showing real app icon, badges, cleaned downloads/version/status panel, and cached description blurb) alongside a scrollable 3-column **Ultime uscite** latest-releases grid (`X` Open, `TRI` / `All New >` for full list, `SQR` live refresh, full front-touch support).

### Fixed
- **Text & badge overlap prevention (`ui.c`, `main.c`)**: Fixed `ui_text_clip_bold()` measuring with Regular glyphs instead of SemiBold glyphs (`clip_copy_font()`), removed the colliding `FEATURED` pill from the `Discover` Home tile and widened badge spacing on Home tiles, dynamically placed the `Ultime uscite` counter badge after the measured heading width, clipped Hero stats values (`discover_draw_kv()`) and grid card bottom version/date strings against remaining pixel width, and dynamically centered the `Open spotlight` CTA and empty-state `SQR Refresh` pill.

## 1.08

### Added
- **Persistent startup version cache (`ux0:data/BrewStore/vercache.txt`)**: Caches `eboot.bin`/version probe results per `(dir_name, param.sfo APP_VER, param.sfo mtime, eboot.bin size, eboot.bin mtime)` (`bs_scan_games_ex()` in `scan.c`), eliminating repeated deep binary scans on subsequent launches.
- **Live startup scan progress & deep-scan skip**: `bs_scan_games_ex()` now drives live throttled boot screen updates (`2% -> 14%`) showing the current Vita/PSP/package scan step (`g_boot_detail`), keeps power awake (`sceKernelPowerTick`), and lets users hold/press `O` (`Skip deep scan`) to bypass deep `eboot.bin` probing if needed while still indexing every `param.sfo`.

### Changed
- **Faster catalog & eboot scanning**: Pre-normalizes catalog titles once per pass in `bs_updates_classify()` and `bs_slug_map_build()` (`match.c`), pre-filters keyword scans and skips redundant `eboot_window_is_lib()` work in `scan_eboot_chunk()`, enlarged FSELF header reads to `4 KB`, bounded segment decompression (`6 MB` per segment, `8 MB` per `eboot.bin`), bumped `BS_SCAN_MAX` to `256`, and started `boot_worker` smoothly from `15%`.

### Fixed
- **Startup hang at `2%` ("Scanning installed apps...")**: Fixed a deterministic infinite loop in `scan_eboot_zlib_seg()` (`scan.c`) when `inflate()` returns `Z_NEED_DICT` (`> 0`) or makes no progress (`if (zrc != Z_OK) break;`), stopped falling back to raw 8 MB binary scanning on `SCE\0` executables (and skipped non-plain `enc != 2 && enc != 0` segments), and fixed `70%` monotonic install progress bar / `100%` completion display and post-scan `"VPK installed"` toast timing (`main.c`).

## 1.07

### Added
- **Cancel background downloads**: added `bs_net_download_cancel()` (`cancel_req` checked on every curl progress tick and retry wait) so active or paused background downloads can be cancelled from the top header bar (`Cancel`), from `Downloads` (`Cancel DL` pill or `DPAD_L`), or via `TRI` (`Remove`) on an active queue item. Removes incomplete `.part` files cleanly and logs the cancellation.
- **PSP NEW / UPD badges**: `boot_worker` and `catalog_probe_worker` now check `https://store.brewology.com/psp/new/` alongside PS Vita; the Home `PSP` tile and `PSP homebrew` screen show `%d NEW` / `%d UPD` / `%d PBP` badges, and `CAT_PSP_NEW` supports `Clear NEW` (`DPAD_L`).

### Changed
- **Faster 60 FPS VPK, PSP & Data installation with progress bar**: added byte-level extraction progress (`zip_extract_ex()` in `vpk_zip.c`, monotonic `10%–65%` + promotion stages in `vpk_installer.c`), moved VPK/PBP/PSP ZIP/Data ZIP installation to the `bs_install` worker thread so the overlay renders a smooth 60 FPS spinner + live progress bar (`%`), added 128 KB ZIP write buffering with parent-directory caching (`last_dir`), throttled callback updates cleanly, replaced recursive folder deletion in `vpk_installer.c` with iterative heap traversal, and bumped `copy_pkg_file` / `copy_pkg_progress` to 64 KB.

### Fixed
- **Offline / No-Wi-Fi stability hardening**: guarded `bs_net_fetch*` / `bs_net_download*` / `bs_net_diag`, `icon_thread` (`img.c`), `pf_worker` (`shots.c`), `net_ensure_mode()`, `open_help()`, and shutdown joins (`15 s` timeout) so disconnected Wi-Fi never hangs on dead DNS lookups or causes shutdown crashes; offline caches continue working without network calls.
- **Chronological `New` category order**: preserved Brewology's upload sequence (`BsRow.ord` stored in `index.txt` and honored on same-day comparisons in `cmp_date_desc()`), avoided sorting live `/new/` pages alphabetically when set to `Newest`, reset sort to `Newest` when entering `New` / `PSP New`, and refreshed live `/new/` after 120 s when online so newly released apps appear first in exact release order instead of scattered.

## 1.06

### Added
- **PSP update detection**: BrewStore reads the version inside the installed `EBOOT.PBP` (`APP_VER`, or `DISC_VERSION` when `APP_VER` is missing) and compares it with the catalog. PSP rows show `installed vX` and `update`, and the PSP detail shows the local version and the `Update` pill.
- **Install a local `.pbp` without network**: a new `Install local .pbp` tile on the PSP screen lists the `.pbp` files in `ux0:pkgs`, shows the size of each file, and installs the selected one to `ux0:pspemu/PSP/GAME`.
- **Reuse a downloaded PSP game**: when the `.pbp` is already in `ux0:pkgs` with the same SHA-256, BrewStore skips the download and installs the local copy.
- **Separate PSP catalog**: a new `PSP` tile on Home opens a dedicated PSP screen with New, Games, Apps, Emulators, Plugins and Tools. Lists load from `https://store.brewology.com/psp/<category>/` and detail pages from `/psp/<slug>/`. No PSP row ever appears in the PS Vita categories.
- **Platform field in the catalog data**: `BsRow` and `BsDetail` carry `plat` (`0` Vita, `1` PSP). The list parser reads the platform from each row link, so mixed web search results keep the correct platform.
- **Separate saved keys**: favorites, pins, queue items, download history and catalog links now store the platform. The same slug can exist on both platforms without collisions.
- **PSP download path**: `.pbp` files keep their extension and install to `ux0:pspemu/PSP/GAME`; the detail page shows a `PSP` pill and the list shows a `PSP` tag.

### Changed
- **Home grid**: 4 columns for thirteen tiles, so the PSP entry fits without a second page.
- **Offline catalog** stays Vita-only: PSP pages always load live (or from the page cache), so the local index cannot block PSP results.

### Fixed
- **PSP file size**: PSP pages put the SHA-256 in a table cell instead of a `title` attribute, so the size was never parsed. The detail screen now shows the size of the PSP game in MB or GB.
- **PSP games marked installed**: BrewStore scans `ux0:pspemu/PSP/GAME` and shows `installed` on PSP rows and the `Installed` pill on the PSP detail, so a game present in Adrenaline is also visible as installed in the catalog.
- **PSP file and folder names**: each PSP download keeps its own file (`<slug>.pbp`) and installs to its own folder `ux0:pspemu/PSP/GAME/<SLUG>`. Before, every game used `EBOOT.PBP` and the new game replaced the old one.

## 1.05

### Added
- **Ignore update per app**: DPAD Right (or the Ignore/Unignore pill, by touch) on a linked app in Updates hides its update; it moves to the Up to date tab under Ignored updates and no longer counts in badges or Queue all. Stored in pins.txt.
- **Recent searches**: the search key opens a picker with the last 8 searches (searches.txt) plus New search; SQR clears the history.
- **PSP / Adrenaline support**: .pbp files and .zip archives containing EBOOT.PBP are installed to ux0:pspemu/PSP/GAME with a free-space check (PSP PBP pill in Packages, also on download completion).
- **Sizes before uninstall**: the uninstall confirmation shows the size of ux0:app/<id> and ux0:data/<id> (bounded scan, shown with + if capped). Settings lists free space of uma0: and imc0:.
- **Diagnostics**: brewstore.log in ux0:data/BrewStore (64 KB rotation to .old) and Settings > Network & SSL test (Wi-Fi, SSID, signal, IP/DNS, cacert.pem, Brewology HTTPS latency).
- **Faster catalog loading**: each worker thread reuses its own curl handle (keep-alive/TLS session); handles are never shared between threads and are released when workers exit.

### Fixed
- **Random background HTTPS/TLS crash (`md_rand.c:327` `ssleay_rand_add` `abort`)**: Serialized OpenSSL PRNG calls (`RAND_set_rand_method` wrapper protected by a recursive mutex) to eliminate the multi-thread race in VitaSDK's OpenSSL 1.0.2i between background catalog sync (`bs_sync`) and concurrent icon/screenshot/download workers.
- **Per-console startup scan hardening (`scan.c`)**: Fixed unsigned 64-bit integer wraparound checks and 32-bit `fseek` range validation when scanning installed `ux0:app/*/eboot.bin` headers, and moved the 16 KB zlib buffer off the main stack.
- **Stack & concurrency hardening (`main.c`, `net.c`, `store.c`, `updater_main.c`)**: Increased main thread stack size (`1 MB` in BrewStore, `512 KB` in updater), moved `hash_existing`'s 64 KB buffer to the heap, prevented re-entrant `bg_finish()` / `fetch_page_ui()` during modal waits, guarded concurrent `bs_update_check()` / `bs_update_install()` downloads, refreshed open pin picker indices when background sync updates the catalog, and fixed an off-by-one bound check in `bs_html_to_text()`.

## 1.04

### Added
- **Full front touchscreen support** (`SCE_TOUCH_PORT_FRONT`) alongside all physical controls:
  - Gesture separation between tap-on-release (`<= 14 px`), vertical drag scrolling, and left/right page or tab swipes.
  - Interactive top header shortcuts (`BrewStore` logo to Home/Guide, download bar/queue badge to Downloads or Pause/Resume).
  - Tappable tiles, list cards, description/update/queue tabs, filter/sort chips, footer hints (with `L`/`R` split hitboxes), screenshot viewer, settings rows, app-linking picker, and modal buttons.
- **Background download queue enhancements**:
  - Smart anti-standby (`Keep Wi-Fi awake`) using `sceKernelPowerTick` while downloads or catalog sync are running.
  - Real free-space pre-check before downloading and queue space summary (`ux0:` size for package + extraction + promotion).
  - **Night Mode (`After queue finishes`)**: auto-sleep when queued downloads finish, or smart reboot if a plugin (`.skprx`/`.suprx`) was downloaded.
  - Download History tab (`Install/Retry`, `Retry`, `Remove`) and `DATA ZIP` extraction prompt to `ux0:data/<root>`.
- **Smart local version detection** (`scan.c`, `sfo.c`, `vercmp.c`):
  - Falls back beyond `param.sfo` (`00.00`/`01.00`) to `version.txt`/`ver.txt`/`VERSION`/Lua scripts and compressed/uncompressed FSELF `eboot.bin` binaries (`PT_LOAD` segments, `X.Y`/`X.Y.Z` strings in `.rodata`, filtering out third-party libraries such as `zlib`/`libFLAC`) so homebrews like `VitaDB Downloader` v2.9 match Brewology accurately without false update prompts.
- **Catalog badges, dependencies & app tools**:
  - Package type pills (`READY VPK`, `NEEDS DATA`, `PLUGIN`, `PSP MODE`) and dependency checks (`DEPS OK` / missing dependencies), fixing false `PLUGIN` pills on VPK apps.
  - D-Pad Left / Right vector icons (`DPAD_L` / `DPAD_R`) replacing text badges.
  - Manual app-to-catalog linking picker (`Updates`), direct `Launch app` / `Search author` menu on app details, SD2Vita `Export/Restore backup & modlist`, and dedicated embedded self-updater (`updater.vpk`).
- **Brewology LiveArea artwork**: updated `icon0.png`, `startup.png`, and `bg.png`.

### Fixed
- `VitaDB Downloader` and similar homebrews with default `00.00`/`01.00` `param.sfo` entries no longer report `00.00` or trigger bogus updates when their `eboot.bin` matches the Brewology catalog version.
- Normalized `norm_version()` and added `release_version` fallback in `bs_parse_detail()`.
- Ignored false `1.0` XML hits and non-`PT_LOAD` (`0x60000000`) SCE binary segments during version scanning.

## 1.02

### Added
- Multi-file app pages: when an app offers several files (vpk/zip/pkg), a
  Files screen lists them all with sizes; `X` downloads the selected file,
  `TRIANGLE` downloads all files in sequence.
- Self-update: the app checks GitHub Releases (`theheroGAC/BrewStoreVita`)
  on startup and from the Guide screen (`TRIANGLE` = check, `X` = download).
  The update VPK is saved to `ux0:pkgs`; close BrewStore and install it from
  Packages (a running app cannot overwrite itself). Already-seen versions
  are not shown again.
- Download progress for updates: the same download card (bar, percent,
  speed, ETA) is shown while fetching the update VPK.
- Uninstall from the Updates screen: `SQUARE` removes `ux0:app/<TITLE_ID>`;
  when `ux0:data/<TITLE_ID>` exists, `TRIANGLE` also deletes save data.
- `.part` files can be deleted from the Packages screen.
- Icon disk cache in `ux0:data/BrewStore/icons/` — icons load offline after
  the first download.
- Touch support on the home screen tiles (calibrated panel coordinates).
- Background catalog probe: every 30 minutes the app fetches the first page
  of the "new" category and triggers a full catalog sync when fresh content
  is detected.
- Update badges: installed apps with a newer catalog version show `update`
  instead of `installed`; the detail page shows an `Installed` /
  `Update available` pill.
- BrewStore itself is detected as installed in the catalog lists.
- Downloads-all (`TRIANGLE`) on the Files screen with per-file prompts.
- FreeType-based text renderer for sharper fonts.
- Button glyphs in hints/dialogs (cross, circle, triangle, square, stick,
  power) instead of plain text labels.
- Download/install card moved up so it no longer covers the on-screen
  keyboard.

### Fixed
- `param.sfo` corruption that made VitaShell reject the VPK with
  `0x80105a03`.
- Zip files missing from the Files screen when their table rows lacked a
  SHA-256 attribute.
- Crash when opening some app pages: image decoder now validates PNG/JPEG
  magic bytes before decoding.
- GPU crash risk: icon textures evicted from the cache are now freed outside
  the draw pass.
- Crash on malformed `param.sfo` during installation: the SFO parser now
  bounds-checks all offsets and entry counts.
- Wrong glyphs from a FreeType cache key collision; atlas exhaustion no
  longer makes text disappear.
- Silent corruption during ZIP extraction: short writes are now detected.
- Download percent overflow with large fonts; cancel works with `X` and `O`.
- Queue downloads no longer auto-launch the installed app.
- Toast animation no longer slides over the header progress bar.
- Self-update no longer fails trying to install over the running app.
- Badge overlapping info rows on the app detail page.
- `ux0:pkgs` creation: misleading `stat` check removed, real `errno` shown.

## 1.01

- Ported to PS Vita as a VPK (unsafe fself for promoter permissions).
- VPK install via ZIP extraction + FPKG `head.bin` + SCE PromoterUtil.
- Download card with progress, speed and ETA; resumable `.part` files.
- Packages screen with install/delete and `.part` support.
- Installed-apps scan and update comparison.
- Favorites, queue, history, backup/restore, cleanup.
- Screenshots viewer, offline catalog index, search.
