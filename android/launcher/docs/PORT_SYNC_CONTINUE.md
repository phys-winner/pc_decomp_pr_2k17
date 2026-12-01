# Prompt: continue the port sync session of 24 November 2026

> **Status (end of the evening continuation):** the pass is COMPLETE — every port reported (`build/port-sync-session/reports/*.md`),
> the summary table is at the top of `docs/PORT_AUDIT.md`, `docs/PORT_SYNC_PROMPT.md` carries the decisions of 24 November, and the
> owner received the final summary with the open questions. Follow-up prompts: `ut3/prompts/pixel10-vulkan-black-scene.md`,
> `prey_2017/prompts/offline-shader-library.md`, `the_void/prompts/vulkan-offline-shaders-common-library.md`,
> `crashday/prompts/s3tc-no-d3dx9-astc-base.md`. This file is kept as history.

Copy the text below into a new session whose working folder is `E:\static_recompilation\launcher`.

---

Continue the port sync that was stopped on 24 November 2026 because the usage limit was close. You coordinate;
per-port work is done by one agent per port, **at most two agents at a time, no sub-agents inside agents**
(the account's usage limit is shared — the first attempt with eight agents hit it twice).

## Read first

1. `E:\static_recompilation\launcher\build\port-sync-session\BRIEF.md` — the owner's request (verbatim), the
   uniform 11-item target, the device table and lock protocol, the rules, the report format, and sections 7–8
   (pitfalls; the owner's decisions of the evening). Every agent gets this file as its brief.
2. `E:\static_recompilation\launcher\build\port-sync-session\reports\*.md` — condensed reports of the finished
   ports with their open questions: `bioshock`, `crashday`, `homm5`, `stronghold_crusader`, `the_void`, `ut3`,
   `frostpunk`, `early-trio`.
3. `E:\static_recompilation\launcher\build\port-sync-session\BASE_CHANGES.md`, `docs/PORT_AUDIT.md`,
   `docs/PORT_SYNC_PROMPT.md`, `docs/INTEGRATION.md`.

First actions: `adb devices` (never touch the serial starting `5hgunf`; the owner's reference device starting
`61151JEA` was absent, the Pixel 10 was behind a keyguard); remove stale folders in
`build/port-sync-session/locks/`; run `python tests/run_tests.py` in the launcher (it passed after the last base
change — aliases); check `git status` / `git log` in each project you touch, because other sessions of the owner
commit in the same trees (Heroes V 0.8.3-dev, The Sims 2 0.3-dev, Frostpunk 0.3.2.1-dev, Stronghold edits —
all intermediate, accepted as valid; build on them, never revert).

## The owner's decisions so far (binding)

- Common renderer mode ids: `gles`, `vulkan`, `vulkan-turnip`, `vulkan-panvk`; old ids go into the mode's
  `"aliases"` (the base supports them). DXVK is dropped everywhere. Slow modes on weak devices stay offered.
- PanVK: one maximally stable reference build for all ports, in the shared folder
  `E:\static_recompilation\launcher\drivers\panvk\` with a manifest (the Frostpunk agent was building the superset
  of BioShock's pinned `6e85bc6f…` and Frostpunk's 20 November build `04bde80d…`); until it exists, BioShock's
  binary is the reference. The owner will test stability later.
- Frostpunk: FSR 3 upscaling / frame generation gone with DXVK is accepted; the Qualcomm system driver is no
  longer blocked by port policy; all launcher strings are to be translated into the 11 additional languages;
  Pixel 10 performance later.
- UT3: the shader translator for mods stays; OpenAL only on Android 10+ — it cannot be enabled in the game's
  settings below that, and an attempt shows «Ваша версия Android — <версия>. Эта функция поддерживается начиная
  с Android 10»; the POCO `UTEngine.ini` stub is not a blocker.
- Stronghold: the parallel session's edits are valid; the APK stands as built.
- The Void: OpenGL ES is what players get now; the Vulkan fix, offline fixed-function shaders, removal of
  bytecode and the common library of both editions are a later project —
  `E:\static_recompilation\the_void\prompts\vulkan-offline-shaders-common-library.md`.
- Crashday: direct S3TC in GLES, a port without d3dx9 (its image is not to be edited) and mixed lists in
  `astcFormats` of the base are a later project —
  `E:\static_recompilation\crashday\prompts\s3tc-no-d3dx9-astc-base.md`.
- Honor LLD-L31 and Huawei POT-LX1 were wiped of all other games at the owner's request (18 and 16 GB free);
  the UT3 agent pushed UT3 data there.

## State of each port when the session stopped

| Port | State | What is left |
|---|---|---|
| BioShock | Done, report written; APK `a8e7c54a…` | Nothing in this pass (see open questions) |
| Crashday | Done; APK `81af63a0…` | `port.json` was renamed to the common ids AFTER the build: repackage (no native rebuild) and re-check the launcher on one device |
| Heroes V | Done; APK `064f7fbc…` | Checks were of the main menu only; the owner's own commits moved on |
| Stronghold Crusader | Done; APK `b706eed4…` | — |
| The Void | Done as far as GLES; APK `ce232c97…` | After the build: ids renamed in `port.json`, `void_draw.c`, `android_main.c` → native rebuild of both editions + repackage + one GLES start |
| UT3 | Main report done; APK `c29557a2…` (no DXVK, PanVK, Vulkan 1.0, minSdk 26) | **Interrupted follow-up**: the OpenAL Android-10 gate was compiled, OpenAL was being rebuilt, data was pushed to the Honor (Android 9) and the Huawei (Android 10), the runs with OpenAL were in progress. Finish: verify the gate and the dialog on Android 9, OpenAL sound on Android 10, GLES + system Vulkan 1.0 on Android 9 (the first device witness of minSdk 26), rebuild, STATE.md, addendum with the new APK hash |
| Frostpunk | Main report done; APK `5108c641…` (same version name/code as the published 0.3.2.1-dev — needs a new version before publishing) | **Interrupted follow-up**: shared PanVK reference folder + manifest, Qualcomm system row unblocked, 26 strings × 11 languages, rebuild, device check, addendum |
| The Sims 2 | Agent started and was stopped early; nothing reported | Whole task (see its brief below); the tree has the owner's 0.3-dev work |
| Painkiller | Agent stopped twice early; it was writing the texture cache format header | Whole task: build on the base, Turnip/PanVK/user drivers, converter + cache reader in both backends, the rest |
| Prey (2017) | Not started (`D:\ai_test\static_recompilation\prey_2017`) | Whole task: common ids (`native_vulkan`→`vulkan`, `native_turnip`→`vulkan-turnip`), PanVK, real DXGI formats from the GameSDK PAK reader, offline shader library instead of the on-device DXBC compiler in `android/vulkan/lib/shaders.cpp`, ETC2/ASTC cache, minimums, crash journal, HUD; keep the fixed driver policy of `PreyLauncherHooks` unless the owner says otherwise |
| Split/Second, Cryostasis, Heroes IV | Source-level sync done, no devices by instruction | Nothing verified; see `reports/early-trio.md` |

Agents cannot be resumed from this new session: start a fresh agent per unfinished port and give it — besides
BRIEF.md — the row above, the matching condensed report (for UT3 and Frostpunk: tell it to read its own
`STATE.md` entry of 24 November and continue the interrupted follow-up, inspecting what the stopped agent left
half-edited before building), and the per-port task text from `docs/PORT_SYNC_PROMPT.md`. Order: UT3 follow-up
and Frostpunk follow-up first (small), then The Sims 2, Painkiller, Prey; then the two repackages (Crashday,
The Void), which you can do yourself.

After the PanVK reference exists: switch BioShock, Heroes V, UT3, The Void, Crashday, The Sims 2 to
`launcher/drivers/panvk` (each pins the hash from its manifest), one small agent or yourself per port, with a
launcher probe check on a Mali device.

## Coordinator's own remaining work

- Keep `reports/<port>.md` for every finished agent (condensed, with questions) and `BASE_CHANGES.md`.
- When all ports have reported: update `docs/PORT_AUDIT.md` (one table: port → minSdk, GLES, Vulkan per mode,
  modes, texture formats and what each renderer does, shader delivery, audio, crash journal, APK hash, devices)
  and `docs/PORT_SYNC_PROMPT.md` (common ids, aliases, PanVK folder, screenshot rule), and offer the owner the
  wiki additions collected in the "Lessons" lines of the reports (notes 03, 13, 14, 15, 23, 24, 25).
- Base items still open: the launcher's device check on the Pixel 10 failed with "missing driver report" while
  the keyguard was up (re-run unlocked: `python tests/device_launcher.py --driver-apk <BioShock APK> --device
  SERIAL`); the Game Assistant button on realme was not verified (package disabled on the test ROM); Samsung,
  vivo and HONOR texts of the game-mode tip come from support pages, no device; `astcFormats` mixed lists
  (in the Crashday prompt); the base has 4 languages while Stronghold has 11 and Frostpunk 15.
- Give the owner the final summary and the list of conflicts.

## Open questions already collected for the owner (do not decide them yourself)

1. UT3: keep minSdk 26 if the Android 9 run confirms it, otherwise 29/30?
2. Heroes V: the project's CLAUDE.md reserves game-start checks to the owner — the agent stopped at the main
   menu; workarounds (Mali-G76 path) are not surfaced in the launcher; default renderer stays `gles`.
3. BioShock: keep the black-frame note for Mali GLES (it drew correctly on 24 Nov; black frames were seen on
   23 Nov in other saves)? GLES 3.2 minimum not audited; the APK is `debuggable`.
4. Crashday: system Vulkan slower than GLES on mid-range GPUs and Turnip's intermittent device loss on the
   realme (causes not found); no `adpf` launcher option.
5. Stronghold: own shell with copied base classes vs moving onto `port.json`; targetSdk 28; overlay position
   under the edition button; the low-memory heuristic on API 26–29.
6. Languages: grow the base's text table beyond en/ru/de/pl, or let ports carry their own?
7. The Void: show Vulkan as a disabled row with a reason, or keep it hidden until the fix; APK size 402 MB.
8. Frostpunk: mandatory first-start conversion (no CPU decode) vs the shared optional offer; leftover DXVK
   build scripts; the launcher-side ZIP integrity receipt removed by 0.3.2.1.
9. Turnip binaries are community builds without a complete licence manifest (The Void, The Sims 2).
10. Early trio: Heroes IV Equilibris shares the exe and save folder with Complete; Split/Second system Vulkan
    needs `vertexPipelineStoresAndAtomics` (extend the probe or forbid by hook), fixed 6.6 GiB game part,
    `localNetwork` prompt; Cryostasis `game_language` option missing from `port.json`.

## Rules

Those of BRIEF.md: no commits, pushes or releases unless the owner asks; never claim a check that was not run;
judge a renderer mode by a screenshot against a known-good picture; lock a device before every adb start/stop;
pass the NDK explicitly (this PC's `ANDROID_NDK_HOME` names NDK 16); `MSYS_NO_PATHCONV=1` for adb in Git Bash;
write code edits with the Edit/Write tools, not shell heredocs.
