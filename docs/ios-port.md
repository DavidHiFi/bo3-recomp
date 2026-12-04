# iOS port: plan (no Mac available)

Status (2026-11): the port runs on a real iPhone 15 (Zombies, ~30 fps at 100 %). Built by CI (`.github/workflows/ios-build.yml`, manual).

## One app, both games
`bo3.app` = a tiny executable (`tools/ios/launcher_main.c`) + `Frameworks/bo3_zm.framework`, `bo3_mp.framework` (each the whole game,
its `main()` exported) + MoltenVK. The executable loads the one named in `Documents/mode.txt` (default `zm`). The launcher screen's
other-game button writes `mode.txt` and `mode_autoplay` and ends the app (iOS cannot relaunch itself); the next start goes straight
into that game. Both share the install (Documents/extracted, content, private) and the saves. Bundle id kept (`...ios.zombies`) so an
update keeps the files. The CI build needs `ppc/mp` and `ppc/zm` in the private repo.

## Pipeline prewarm
Metal compiles each pipeline in 2-3 s. Every pipeline a run asks for is appended to `shadercache/pipelines_<kind>.list`; the next
run rebuilds them from the cached SPIR-V while the menu is up (`PrewarmStep` in gpu/renderer.cpp, two extra build threads while it
runs). `BO3_PIPELINE_PREWARM=0/1` forces it off/on (default on for Apple only). Untested on device at the time of writing.

## Old plan (kept for reference)

## Why it is feasible
- The game code is recompiled ahead of time to C++ (static recompilation): **no JIT**, so iOS's ban on JIT does not matter.
- Android ARM64 already works, so the CPU side (arm64, byte-swapped loads, SIMDe) is shared.
- SDL3 supports iOS (window, touch, gamepads, audio). The virtual pad / UI code in Java would need a rewrite.
- Vulkan: through MoltenVK (Metal). Gaps the runtime already tolerates: no BC textures (CPU decode), no D24S8 (D32S8),
  no vertex-stage stores (memexport as compute), no host-pointer import (copy mode).

## Hard parts (in order of risk)
1. **Guest memory.** `memory.cpp` maps one memfd at several guest addresses (0xA0000000 / 0xC0000000 / 0xE0000000 aliases)
   and `write_watch.cpp` uses mprotect + SIGSEGV. iOS has no `memfd_create`, and `shm_open` is blocked by the app sandbox.
   Replacement: Mach `mach_make_memory_entry_64` + `vm_map` to create the aliases. SIGSEGV handlers do work in a normal
   (non-debugged) process.
2. **Memory limit.** iOS kills apps by footprint. 512 MiB guest + GPU copy + textures needs the
   `com.apple.developer.kernel.increased-memory-limit` entitlement (needs a paid developer account when signing).
3. **Installer / UI.** `setup_jni.cpp` and the Java activities are Android-only. iOS needs the Files-app document picker
   (UIDocumentPicker) for the game .zar and a native or SDL-drawn launcher.
4. **FFmpeg** (XMA audio, video) has to be built for iOS arm64 (like `thirdparty/ffmpeg-android`).
5. **No libadrenotools / Turnip** (Adreno only): MoltenVK only.

## Done so far (compile-checked only, never run)
- The runtime compiles for iOS arm64 in CI (43/43 files; the profiler and the desktop installer are left out).
- `memory.cpp`: Mach memory entry + `mach_vm_map` for the three physical views (replaces memfd).
- Still unknown on a real device: whether a 4 GiB `mmap` reserve is allowed without the
  `com.apple.developer.kernel.extended-virtual-addressing` entitlement, and the write-watch (mprotect + SIGSEGV) behaviour.

## Building without a Mac
- Apple's SDK cannot be used from Linux legally/practically. Use **GitHub Actions `macos-latest` runners**
  (the repo is on GitHub): CMake with `-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64`, MoltenVK from the Vulkan SDK.
- Installing: an unsigned `.ipa` can be signed and sideloaded from Linux/Windows with Sideloadly or AltServer
  (free Apple ID: 7-day certificate, no increased-memory entitlement).
- Testing needs an iPhone; the 7-day limit and the memory limit may make the free route unusable for this game.
- Not distributable on the App Store (the game's content).

## Suggested order
1. CMake `iOS` branch + CI job that only compiles the runtime (finds the missing APIs without a device).
2. Mach-based memory aliasing behind `__APPLE__` in `memory.cpp` / `xma.cpp`.
3. SDL iOS app shell + document picker for the install.
4. MoltenVK device bring-up (log what the report shows), then performance.
