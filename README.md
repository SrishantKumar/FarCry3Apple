# FarCry3Apple

> **Fan-Made Project:** This is an unofficial, fan-made static recompilation port of **Far Cry 3** (Xbox 360) built for **Mac users** on Apple Silicon (ARM64), with **upcoming support for iPad and iPhone** in active development.

Powered by **ReXGlue SDK `0.13.1`**, **SDL3**, **Vulkan**, and **MoltenVK**.

## Platform Support

- **macOS (Apple Silicon / ARM64)** — Playable desktop port (`FarCry3.app`) with controller and mouse/keyboard support, Metal/MoltenVK presentation, display-space colour grading, performance render profile staging, opening movie PCM audio, and persistent checkpoint/save support under `~/Library/Application Support/FarCry3/`.
- **Upcoming: iPad & iPhone (iOS / iPadOS ARM64)** — Work-in-progress mobile build scaffolding (`FarCry3Mobile`) is included under [`ios/`](ios/) targeting iOS/iPadOS `18.0+` (`arm64`, device family `1,2`). Mobile packaging and full iPad/iPhone release builds are coming in a future update.

## Download & Installation (Mac)

- **Direct DMG Download (Google Drive, ~5.5 GB):** [**Far Cry 3 for Mac (Apple Silicon) `.dmg`**](https://drive.google.com/file/d/1mHTFwbC1VB5PHaYitO_t0lss38CP8RLJ/view?usp=sharing)
- **GitHub Releases:** See [**v0.1.0**](https://github.com/SrishantKumar/FarCry3Apple/releases/tag/v0.1.0) on the [**Releases**](https://github.com/SrishantKumar/FarCry3Apple/releases) page for release notes (the `.dmg` is hosted on Google Drive because it exceeds GitHub's 2 GiB single-file release asset limit).

1. Download the `.dmg` from the Google Drive link above (or from the [**v0.1.0** release](https://github.com/SrishantKumar/FarCry3Apple/releases/tag/v0.1.0)).
2. Open the `.dmg` and drag **Far Cry 3.app** into **Applications**.
3. If macOS Gatekeeper blocks an ad-hoc signed community build on first launch, right-click **Far Cry 3.app** → **Open** (or clear quarantine via `xattr -cr "/Applications/Far Cry 3.app"`).

## Building from Source (macOS)

Requires **ReXGlue SDK `0.13.1`**, **CMake ≥ 3.25**, **Python 3**, **ffmpeg**, and your own legally dumped Xbox 360 copy of Far Cry 3 placed/extracted under `assets/`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target FarCry3 --parallel 2
./tools/package.sh
```

## Repository Contents

- [`CMakeLists.txt`](CMakeLists.txt) — macOS app bundle build configuration (`FarCry3.app`), render-profile archive generation, opening audio extraction, and runtime library bundling.
- [`FarCry3_manifest.toml`](FarCry3_manifest.toml), [`functions.toml`](functions.toml) — ReXGlue recompilation manifest and function configuration.
- [`src/`](src/) — Apple port entry point (`main.cpp`), cross-platform bundle path helper (`bundle_resources.h`), physical memory hooks (`physical_memory.cpp`), and opening movie PCM audio player (`opening_audio.cpp`).
- [`resources/`](resources/) — Runtime configuration (`FarCry3.toml`), SDL controller mappings (`gamecontrollerdb.txt`), and app icon (`FarCry3.icns`).
- [`tools/`](tools/) — Game asset extractor (`extract.py`), ReXGlue `0.13.1` runtime patches (`rexglue-0.13.1-*.patch`), Mac graphics preset builder (`prepare-render-profile.py`), presentation shaders (`mac-presentation/`), CMake asset stager (`stage-game.cmake`), and DMG packager (`package.sh`).
- [`ios/`](ios/) — Upcoming iPhone and iPad (`FarCry3Mobile`) CMake configuration, build/packaging scripts, entitlements, and ReXGlue iOS patch.
- [`runtime/mac-arm64/`](runtime/mac-arm64/) — Patched ReXGlue kernel and Xenos Vulkan runtime dylibs (`librexkernel.dylib`, `librexgpu-xenos-vulkan.dylib`).
- [`NOTES.md`](NOTES.md) — Engineering log tracking graphics, physical memory, and performance measurements.

> **Disclaimer & Excluded Assets:** This is a non-commercial, fan-made preservation and compatibility project and is not affiliated with or endorsed by Ubisoft. Disc images (`Far Cry 3.iso`), extracted copyrighted game assets (`assets/`), generated recompilation C++ files (`generated/`), build outputs (`build/`), and packaged disk images (`dist/`) are excluded via [`.gitignore`](.gitignore).
