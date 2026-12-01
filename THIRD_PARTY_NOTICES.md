# Third-party notices

Original port code is GPL-3.0-or-later; see LICENSE and NOTICE. Existing dependency licenses and copyright notices remain applicable to their respective files.

| Component | Use | License / notice |
| --- | --- | --- |
| pcrecomp runtime | Static recompilation runtime | MIT; `native/runtime64/LICENSE` (copyright 2026 sp00nz) |
| Frostpunk port code | Shared host and renderer foundations | GPL-3.0-or-later; original port copyright 2026 Eugene (phys-winner) |
| bcdec | BC texture decoding | MIT; `third_party/bcdec/LICENSE` |
| meshoptimizer | Mesh processing | MIT; `third_party/meshoptimizer/LICENSE.md` |
| Arm astcenc | ASTC texture encoding | Apache-2.0; `licenses/astcenc.Apache-2.0.txt` |
| Mesa / Turnip | Bundled Adreno Vulkan driver | `licenses/Mesa-MIT.txt` and `licenses/Turnip-LICENSE-NOTE.txt` |
| Mesa / PanVK | Bundled Mali Vulkan driver | `licenses/Mesa-PanVK-NOTICE.txt` |
| adrenotools | Custom driver loading | BSD-2-Clause; `licenses/adrenotools.BSD-2-Clause.txt` |
| linkernsbypass | Android linker namespace support | BSD-2-Clause; `licenses/linkernsbypass.BSD-2-Clause.txt` |
| DXVK | Offline shader translation; optional mods profile | zlib license; `licenses/DXVK.txt` |
| AMD FidelityFX FSR 1 | Optional spatial upscaling | MIT; `licenses/FSR1.txt` |
| Android NDK / LLVM libc++ | Android glue and C++ runtime | Retains upstream notices in the Android NDK distribution; Apache-2.0 with LLVM exceptions for libc++ |
| Android platform zlib | System compression library | zlib license; dynamically linked platform library |

External library sources are pinned Git submodules; see `.gitmodules`. The adapted runtime and shared launcher are included as project sources, retaining existing notices. The optional Windows texture converter uses the zlib submodule (zlib license; `third_party/zlib/LICENSE`). Binary GPU runtimes remain separately supplied build inputs. Preserve their notices when supplying or redistributing those components. The APK carries dependency notices in `assets/licenses`; the launcher lists that directory.

The original Prey DLLs, Bink DLL, Microsoft runtime inputs, game archives, media, and generated translations of proprietary code retain their owners' rights. They are not relicensed by this repository's GPL grant. Building a translation does not by itself establish permission to redistribute that translation.
