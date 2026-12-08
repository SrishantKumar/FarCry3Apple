# FarCry3Apple

Experimental macOS (Apple Silicon ARM64) static recompilation port of **Far Cry 3** (Xbox 360) built with ReXGlue SDK `0.13.1`, SDL3, Vulkan, and MoltenVK.

## Repository Contents

- `CMakeLists.txt` — CMake bundle build configuration (`FarCry3.app`), resource staging, and runtime library bundling.
- `FarCry3_manifest.toml`, `functions.toml` — ReXGlue project manifest and function configuration.
- `src/` — macOS port entry point (`main.cpp`), physical memory hooks (`physical_memory.cpp`), and opening movie PCM audio player (`opening_audio.cpp`).
- `resources/` — Runtime settings (`FarCry3.toml`), SDL controller mappings (`gamecontrollerdb.txt`), and bundle icon (`FarCry3.icns`).
- `tools/` — Game asset extractor (`extract.py`), ReXGlue `0.13.1` runtime patches (`rexglue-0.13.1-*.patch`), audio prep script (`prepare-opening-audio.py`), CMake asset stager (`stage-game.cmake`), and DMG packager (`package.sh`).
- `runtime/mac-arm64/` — Patched ReXGlue kernel and Xenos Vulkan runtime dylibs (`librexkernel.dylib`, `librexgpu-xenos-vulkan.dylib`).
- `NOTES.md` — Engineering log tracking graphics, physical memory, and performance hypotheses and test results.

> **Note:** Disc images (`Far Cry 3.iso`), extracted game assets (`assets/`), generated recompilation C++ files (`generated/`), build outputs (`build/`), and packaged disk images (`dist/`) are excluded via `.gitignore`.
