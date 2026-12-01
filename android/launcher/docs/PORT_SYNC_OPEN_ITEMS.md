# Prompt: open items of the port sync of 24 November 2026 (point 9 of the final summary)

Each part below is independent and is run as its own session, one project at a time, in the order given (A first: the
others build on the shared base). Copy the common block and ONE part into a new session whose working folder is the
folder the part names. Decisions marked **(owner's decision)** were confirmed by the owner on 24 November 2026 (late evening); they are binding.

---

## Common block (paste with every part)

Read `E:\static_recompilation\CLAUDE.md`, the project's own CLAUDE.md / STATE.md, `E:\static_recompilation\launcher\docs\PORT_SYNC_PROMPT.md`
(section "Решения владельца от 24 ноября 2026" is binding: common mode ids `gles` / `vulkan` / `vulkan-turnip` /
`vulkan-panvk` with `aliases`, no DXVK, PanVK only from `launcher/drivers/panvk`, judge renderers by screenshots, check
BC/sRGB/SNORM formats one by one), the summary table at the top of `launcher/docs/PORT_AUDIT.md`, and the port's report in
`launcher/build/port-sync-session/reports/`. Device table and lock protocol: `launcher/build/port-sync-session/BRIEF.md`
(never touch the device whose serial starts with `5hgunf`; game data for most ports is in `D:\!!!to_upload\`, read-only).
The shared base (`E:\static_recompilation\launcher`) changes only additively, under the lock `...\locks\BASE`, with
`python tests/run_tests.py` passing and a line in `build/port-sync-session/BASE_CHANGES.md`. Pass NDK 27.2.12479018
explicitly (this PC's ANDROID_NDK_HOME names NDK 16). No commits, pushes or releases unless the owner asks. Never claim a
check you did not run; record progress in the project's STATE file as you go. Final message: what changed, build command +
APK + SHA-256, device → check → result, open points, lessons.

---

## Part A — one Turnip reference with a complete licence manifest (folder `E:\static_recompilation\launcher`, then each port)

Problem: the ports bundle community Turnip builds without a complete licence manifest, and different ones: The Void
`libvoidturnip.so` (K11MCH1 AdrenoToolsDrivers v26.0.0-rc08, `fdd37852…`), UT3/BioShock `libut3_turnip.so`, Painkiller (the
same `fdd37852…`), Crashday `libcdr_turnip.so` (`203e09bf…`), Heroes V `libh5turnip.so`, The Sims 2 `libs2turnip.so`,
Frostpunk and Prey their own. Inventory every port's Turnip (file, hash, source, version, which Adreno generations).

Do: build ONE Turnip reference from Mesa source in `launcher/drivers/turnip/` the way `launcher/drivers/panvk/` is made —
pinned source archive(s) by SHA-256, the patch set (if any) as a file, a reproducible recipe (`build_turnip.sh`, NDK and
Meson versions), `MANIFEST.json` (library hash, Vulkan version, supported Adreno generations, min Android API from the import
table, history of the hashes it replaces), and `NOTICE.txt` with the licences of every component compiled in (Mesa's MIT
core plus each third-party piece's own licence — derive the list from the build, not from memory). It must cover Adreno
6xx and 7xx at least as well as the builds it replaces (check A6xx/A7xx support and the features the ports need: BC
formats, Vulkan 1.3 for Frostpunk/Prey). Then switch every port to it (pin the manifest hash, ship the NOTICE), one port
at a time, each with a launcher probe and one game start on an Adreno 6xx (POCO / realme RMX3371) and a 7xx device (realme
RMX3851) judged by screenshot against the previous Turnip. Keep adrenotools and its hooks; if their licences are not
shipped yet, add them to the same NOTICE.

## Part B — the shared base speaks the ports' languages (folder `E:\static_recompilation\launcher`, then Frostpunk and Stronghold)

Problem: the base's text table has en/ru/de/pl; Stronghold ships 11 languages and Frostpunk 15, so their base screens fall
back to English or carry private copies of the translations.

Do **(owner's decision: the target set is Frostpunk's 15 languages)**: move the base's texts to a table that holds every
language of the target set (Frostpunk's layer — `Texts.translated` over `assets/launcher/translations.json` — is the model),
translate every base string (including the game-mode tip in `HyperOs.java`, the HUD rows, driver and texture messages),
keep the language picker and the system-language fallback, and let a port add its own strings for any of these languages
through port.json. Check every string on screen in at least one Latin, one Cyrillic and one CJK language; scan short
strings for context errors (the Frostpunk pass found GB/KB/Auto/port/driver/Play mistranslated). Then reduce Frostpunk's
and Stronghold's private translation layers to their port-only strings, keeping their screens identical.

## Part C — The Void: no separate work here

The owner's decision: the Vulkan modes are NOT shown as disabled rows; the Vulkan renderer is to be restored instead, with
`E:\static_recompilation\the_void\prompts\vulkan-offline-shaders-common-library.md` (a Vulkan renderer that draws the game,
offline fixed-function and programmable shaders, removal of the Direct3D bytecode and of stale shader assets, one common
library for both editions). The 402 MB APK size is addressed by that prompt's shader-library parts; nothing else to do here.

## Part D — Stronghold Crusader: shell, target SDK, overlay, low-memory signal (folder `E:\static_recompilation\stronghold_crusader`)

Problem: the port keeps its own launcher shell with seven base classes copied verbatim; targetSdk 28 (legacy storage);
the FPS overlay sits under the edition-switch button in the main menu; on API 26–29 a low-memory end is guessed by the
agent's own rule (a trim warning within 15 s of the last log line).

Do: (1) **(owner's decision: migrate)** move the launcher onto the shared base (`port.json` + hooks), keeping the three
editions in three processes, the importer (GOG, ZIP, MD5 dialog), UCP, mods, touch controls, CrashMonitor causes and the
11 languages (after Part B); remove the copied classes and the drift test once nothing copies them. (2) **(owner's decision)** raise targetSdk to the base's (37): replace legacy storage by the base's file access (all-files access or the
storage access framework) with a migration that keeps players' existing folders and saves, verified on API 28 and 36.
(3) Move the FPS overlay out of the edition button's area (or anchor it to the corner the base uses) in all three
editions. (4) Replace the low-memory guess on API < 30 by a signal the base defines for every port (e.g. a journal of
`onTrimMemory` levels and the last `ActivityManager.getMyMemoryState` written before the end, read at the next start) —
add it to the base if it is missing.

## Part E — the early trio (folders `E:\static_recompilation\split_second`, `cryostasis`, `homm4`; sources only, no device checks unless the owner allows)

- **Heroes IV**: Equilibris runs the same lifted `heroes4.exe` and shares `/sdcard/Heroes4/userdata` with Complete. Give
  Equilibris its own executable entry (`h4mod.exe`) and its own save/profile folder with a one-time migration that leaves
  Complete's saves untouched; label the edition in the host's crash journal. Also: AAudio route recovery, the reason for
  minSdk 28 (lower it if the code allows).
- **Split/Second**: (1) system Vulkan needs `vertexPipelineStoresAndAtomics` — extend the base's `vulkanRequires` to
  express required features (additive base change with a probe test) rather than a hook; (2) **(owner's decision: a free
  folder with all-files access, keeping the copy as an option)** the fixed 6.6 GiB copy of the game into `{files}/game`;
  (3) `localNetwork: true` triggers a permission prompt on Android 17 before the first start — remove it if nothing needs
  local networking, else explain it in the launcher; (4) `BUILD-NOTES.md` says PanVK is not packaged while the code
  packages it — make the docs match the code, PanVK from `launcher/drivers/panvk`.
- **Cryostasis**: add the `game_language` option the hooks read to `port.json`; the manifest demands GLES 3.2 for the whole
  APK although a Vulkan mode exists — mark the GLES requirement as not required (the launcher checks per mode); wire the
  texture converter only after adapting its reader to this game's DDS (2,713 files), and bundle Turnip (Part A) and PanVK.
