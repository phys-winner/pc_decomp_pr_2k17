# Prey (2017) for Android ARM64

**Version: 0.3-dev (versionCode 6)** · An unofficial, experimental Android port using static recompilation and a native Vulkan renderer.

This project is compatible with the **base game of [Prey (2017) on Steam (App ID 480490)](https://store.steampowered.com/app/480490/Prey/)**. The APK also contains a separate experimental **Mooncrash (`whiplash`)** edition, available when its required files are installed.

Project repository: [phys-winner/pc_decomp_pr_2k17](https://github.com/phys-winner/pc_decomp_pr_2k17).

You must provide your own legally obtained PC game files. The source repository does not include the original game installation. This is a community project, unaffiliated with Arkane Studios or Bethesda Softworks.

## What the port does

The Windows x64 game code is lifted to C and compiled ahead of time for Android ARM64. A host compatibility layer supplies the Windows services used by the game. The RDVK renderer implements the required Direct3D 11 behavior on Vulkan, with offline translated shaders. The port also provides native audio, video playback, touch controls, gamepad and mouse input, and a launcher for selecting game files, drivers, and texture conversion.

This is a development release. Performance, rendering, and stability depend on the scene, device, and Vulkan driver; full campaign completion is not certified.

## Device requirements

- Android 11 or later (API 30+), with a 64-bit ARM (`arm64-v8a`) userspace.
- A GPU and driver providing Vulkan 1.3 and the features required by the launcher's compatibility probe.
- Enough free storage for the PC installation and, where needed, a separate converted texture cache. Leave additional space for saves and shader caches.
- Substantial memory headroom. There is no established universal minimum RAM requirement; an 8 GB Mali tablet is among the tested devices.

Development testing has covered Adreno 735 (realme RMX3851), Mali-G615 (Lenovo TB373FU), and PowerVR DXT-48-1536 (Pixel 10). These results do not imply support for every GPU in the same family.

## Install and supply game files

1. Install the development APK on your Android device. Local publication artifacts are placed in `pub/`, using the naming convention `prey-0.3-dev-<commit>.apk`, with a matching `.apk.sha256` checksum file.
2. Copy your Steam base-game installation to the device, preserving the directory layout, or select it through the launcher. The default shared-storage folder is `/storage/emulated/0/Prey_2017`.
3. Keep at least the following content from the base installation:

   ```text
   Prey_2017/
     Binaries/Danielle/x64/Release/PreyDll.dll
     Binaries/Danielle/x64/Release/bink2w64.dll
     Engine/
     GameSDK/
     Localization/
     system.cfg
   ```

   Keep the complete `Engine`, `GameSDK`, and `Localization` trees, including level packs, `GameSDK/Precache/patch.pak`, and `GameSDK/Videos`. Missing videos can leave blank character-selection or tutorial screens.
4. Open Prey, grant the requested file access, and select the game folder. The launcher also supports mounting an **uncompressed (Store method) ZIP/ZIP64 archive** without extracting the game. Keep the same relative paths inside the archive.
5. Select a compatible renderer and complete texture conversion if the launcher requests it, then start the game.

The expected base-game `PreyDll.dll` SHA-256 is:

```text
7d6e322f61b28331095a400f0ba5f09bd9a39c57bf993602285dd6acb05311a7
```

The lifter validates this input. Other executable revisions and store editions have not been established as compatible. Use the `Danielle` base-game files, rather than files from `Whiplash`.

## Handheld frontends and shortcuts

The public intent starts `prey` (Prey) or `whiplash` (Mooncrash) with saved options. Omit `edition`
to use the last played edition. Missing setup opens the normal launcher; a running game is brought
forward without switching or killing it. Long-press the app icon for installed-edition shortcuts.

```sh
adb shell am start -n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH --es edition prey
adb shell am start -n com.prey.staticrecomp/.Launch -a com.prey.staticrecomp.action.LAUNCH --es edition whiplash
```

See [frontend setup](android/launcher/docs/FRONTENDS.md) for ES-DE XML and Daijishō player commands.
Only the `edition` string is accepted; paths, options, game arguments and commands are rejected.

## Graphics and controls

The initial graphics preset is **Low**, with **50% render scale**. Higher render scales increase GPU time and memory use. The launcher exposes bilinear scaling, FSR 1 and SGSR 1 (Snapdragon Game Super Resolution 1, works on every GPU); both spatial upscalers can improve sharpness at an additional GPU cost.

The optional **Potato graphics** launcher switch forces all saved graphics quality settings to Low at each start, selects bilinear upscaling, and reduces draw distances, LOD detail, and shadow costs below the regular Low preset. It disables anisotropic filtering and fog/particle shadows while preserving the selected render resolution. Auto render scale stays at 50% when this switch is enabled or disabled; explicit saved choices (including 20% from older APKs) stay unchanged. This option is off by default.

| GPU / driver | Development guidance |
| --- | --- |
| Qualcomm Adreno | Use bundled Turnip or a compatible imported Turnip driver. The stock Qualcomm Vulkan path is disabled because it can hang during Lobby rendering. |
| ARM Mali | PanVK and the system Vulkan path are available on compatible devices. Support depends on the GPU and driver/kernel combination. |
| PowerVR | Use the compatible system Vulkan driver and perform texture conversion when requested. |

Drivers without the required BC texture formats need the launcher's converted texture cache. Conversion preserves the original game files and creates a separate cache. Allow the initial conversion to finish; skipping it can make level loads much slower.

Touch controls include movement, aiming, contextual actions, the weapon wheel, and configurable port settings. Gamepad, mouse, and gyroscope input are also implemented. Some interactions use a hold gesture; for example, the touch pause control requires a short stationary hold.

**Game language** (text and voices) is a launcher option. It needs that language's packs in `Localization/`; without them the game runs in English. **Cheats** are inside the game: open **Port settings** (the PORT button of the touch controls, or the row in the game's menu), scroll to **Game**, turn on **Cheats enabled** and pick one with **Choose cheat**.

## Known limitations in 0.3-dev

- Mooncrash is a separate edition of the port: it needs its own game files (the `Whiplash` folder of the Steam version) and is chosen in the launcher. It has been tested less than the base game.
- Scene loading, first-use UI, and some elevator sequences can still hitch, particularly on Mali hardware.
- Heavy combat, GLOO effects, texture conversion, and high render resolutions can reduce frame rate or increase memory pressure.
- Stock Qualcomm Vulkan can hang; use Turnip.
- Physical gyroscope and input handover behavior still needs broader user testing.
- This APK uses the project's development signing key and is debuggable. Preserve your local keystore for compatible updates. It is not a Play Store production release.

## Source layout

| Path | Purpose |
| --- | --- |
| `android/app` | Android activity, input, resources, and application manifest |
| `android/host` | Windows compatibility layer and game-specific native integrations |
| `android/steam` | Local implementations of the Steam imports used by the game |
| `android/vulkan` | Native RDVK renderer and shaders |
| `android/texcache` | Texture conversion and cache support |
| `native/runtime64` | Adapted static recompilation runtime, retaining its MIT license |
| `config` | Module hashes, function catalogs, and pipeline priority data |
| `tools` | Lifting, compilation, shader preparation, and diagnostic scripts |
| `tests` | Focused host-side regression checks |
| `third_party` | Pinned external library submodules |

`build/`, `generated/`, `pub/`, local research, game files, and signing keys are excluded from Git. APKs are separate release artifacts.

## Building

The current build workflow targets **Windows/PowerShell** and uses Python, an Android SDK, **NDK 27.2.12479018**, and a JDK. Shader-host preparation additionally uses Zig.

Clone with the pinned external sources and install Python dependencies:

```powershell
git clone --recurse-submodules https://github.com/phys-winner/pc_decomp_pr_2k17.git
cd pc_decomp_pr_2k17
python -m pip install -r requirements.txt
```

For an existing checkout, run `git submodule update --init --recursive`. Do not use `--remote` for release builds: the recorded commits define the expected inputs. DXVK includes nested header submodules. `tools/build_rdvk.py` applies the project's Android shader compiler patch to a build overlay, leaving the DXVK checkout clean.

| Submodule | Pinned revision |
| --- | --- |
| `third_party/pcrecomp` | `904ac3129d0c9d05efbeec19a1dce6abbe7f5d26` |
| `third_party/astcenc` | `baff485b0ff36d2f95d28961605106502c653966` |
| `third_party/fsr1` | `a21ffb8f6c13233ba336352bdff293894c706575` |
| `third_party/dxvk` | `0cf05780abd7250c2cd713b7749cf32180157cf5` |
| `third_party/meshoptimizer` | `6daea4695c48338363b08022d2fb15deaef6ac09` |
| `third_party/bcdec` | `026acf98ea271045cb10713daa96ba98528badb7` |
| `third_party/zlib` | `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf` (1.3.1; Windows converter only) |

**A fresh clone still needs generated game inputs and binary GPU runtimes.** These are not supplied by Git submodules:

- The shared launcher source is included in `android/launcher`; `PORT_LAUNCHER` can override its location. Its current source was supplied without an independent Git remote, so it remains an ordinary source directory. The adapted `native/runtime64` is also maintained locally; the pristine upstream lifter is the pcrecomp submodule.
- The pinned Turnip driver and loader libraries belong in `build/gpu-runtime/runtime` (or `PREY_GPU_RUNTIME`). Supply `vulkan.ad07xx.so` with SHA-256 `1d80dfa019659b008e4669311db5b1e4a02af59ff1d5458a98e2f5fe18ed013b`, `libadrenotools.so`, the four hook libraries listed in `tools/build_android.py`, and their `licenses/` directory. The driver comes from [Mr.Purple T30](https://github.com/MrPurple666/purple-turnip/releases/tag/vturnip_mrpurple_T30-toasted.adpkg). Loader binaries must be built or supplied separately; cloning driver source alone does not provide these artifacts.
- Supply `android/launcher/drivers/panvk/libvulkan_panfrost.so` matching the SHA-256 in the adjacent `MANIFEST.json`. The manifest, source references, patch, build recipe, and license notice are included; the `.so` is excluded from Git.
- Generate main-game sources in `generated/preydll`, dependency lifts in `generated/dependencies/msvcp140/recomp` and `generated/dependencies/bink2w64/recomp`, and compile ARM64 objects.
- Prepare `build/shader-offline/rdvk-shaderlib.bin`. `tools/build_shaderlib.py` collects shader inputs from the owner's game, compiles payloads with `tools/shaderlib_host/build.py`, and packs/verifies the library. Existing pipeline cache/warm seeds in `build/shader-seed` are optional; `config/rdvk-pipeline-priority.bin` is used by packaging.

Normal APK, renderer, texture converter, and lifter builds use project-local sources rather than an external Frostpunk checkout.

`tools/lift_prey.py` accepts the path to the base-game DLL and produces the main lift plus the optimized source shape. It also writes `generated/config/PreyDll.pdata.functions.txt` (Whiplash: `generated/config/Whiplash.pdata.functions.txt`) from that DLL's exception directory when the catalog is missing or older than the DLL. `tools/lift_extras.py` writes `generated/host/prey_extra_lifted.c` the same way. Those outputs are not published. `tools/lift_bink.py` handles Bink. `tools/stage_host.py` is a historical initial-staging helper that copies from a companion Frostpunk checkout and rewrites host files. It is not required for routine builds and must not be run on an existing checkout without review.

Menu adaptations are original-dependent copy/insert/xor differences. Supply your own
decompressed movie dumps in `build/gfx/dump` and `build/whiplash-features/gfx-build/dump`,
and FFDec 26.5.0 in `build/tools/ffdec-26.5.0` (or set `FFDEC`). Regenerate with
`python -X utf8 tools/gfx_mods.py` and `python -X utf8 tools/whiplash_gfx_build.py --build`;
check both with the corresponding `--check` commands. The Whiplash builder also needs
its locally extracted inventory, `build/whiplash-features/gfx-movies.json`.
`prey_gfx_deltas.inc` holds one combined compressed stream with a shared 32 KiB dictionary
and independently inflatable movie frames. Original/result length and FNV-1a checks plus
bounds checks make a failed adaptation fall back to the original movie. Native decoder
tests use ASan/UBSan; all-movie round trips skip when local game dumps are absent.
Before preparing a source archive, run `python -X utf8 tools/check_publish.py` to check
tracked files and non-ignored untracked files for private information. This privacy check
does not determine redistribution rights for recovered game code or metadata.

Once the shared dependencies, generated sources, shader library, and compiled objects are prepared, the APK packaging command is:

```powershell
$env:PREY_SHADER_PROFILE = 'normal'
$env:PREY_BUILD_JOBS = '3'
$env:PREY_LIFTED_OBJECTS = (Resolve-Path 'build/arm64/objects-pgo7').Path
$env:PREY_LINK_EXTRA_FLAGS = ''
python -X utf8 -B tools/build_android.py
```

`objects-pgo7` is the prepared object set used for this development release. For a new source compilation, `tools/compile_lifted.py` supports `PREY_LIFTED_SOURCES`, `PREY_LIFTED_OBJECTS`, `ANDROID_NDK`, and `PREY_LIFTED_EXTRA_FLAGS`; its default object output is `build/arm64/objects-lfr`. Select the matching object directory when packaging.

The builder produces `build/android/prey.apk`, verifies its APK signature, checks native packaging, and validates the stored shader-library asset. Unstripped port libraries are retained in `build/android/symbols`. The APK is signed with `build/android/debug.keystore`, which is generated locally if absent and must stay outside Git.

## License

Original port code is copyright (C) 2026 Eugene (phys-winner), licensed under the **GNU General Public License, version 3 or later (`GPL-3.0-or-later`)**. See [LICENSE](LICENSE) and [NOTICE](NOTICE). This is a strong copyleft license; distribution of covered modifications and binaries must satisfy its applicable source and license requirements.

Existing third-party code retains its own license and attribution. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and the license texts embedded in the APK.

The GPL grant does not cover the original Prey executable, DLLs, assets, or translations derived from proprietary game code, and does not grant permission to redistribute them. Prey and related names and artwork belong to their respective rights holders.
