# Far Cry 3 macOS (Apple Silicon M1) Engineering Notes

Format: **Hypothesis -> Change -> Outcome** (one change at a time, evidence-first).

---

## Task A — Stabilize the Build & Packaging Loop (Exit 137 / Memory Pressure)

- **Hypothesis**: Running `make -j4` immediately followed by `tools/package.sh` (`hdiutil create -format ULFO`) exhausted physical RAM on an 8 GB M1 Mac (`hw.memsize = 8589934592`), triggering macOS jetsam/OOM `SIGKILL` (exit 137) and stalling `ULFO` (LZMA) compression over a ~5 GB `.app`.
- **Evidence**:
  - `sysctl -n hw.memsize`: `8589934592` (8 GB).
  - `memory_pressure`: `Pages free: 4197`, `Pages purgeable: 6143`, `Pages purged: 84263809`, `Swapins: 17513776`, `Swapouts: 23011684`.
  - `df -h`: `/Volumes/Zebronics` 58 GiB free (`180 GiB` used); `/System/Volumes/Data` 54 GiB free.
- **Process Change**:
  1. Never chain `make` and `tools/package.sh` in a single run; build with `--parallel 2` / `make -j2` max.
  2. Iterate directly against `build/FarCry3.app`; reserve `tools/package.sh` (and `UDZO` instead of `ULFO` if LZMA stalls) for final release packaging after checking RAM (`memory_pressure`) and disk (`df -h`).
- **Outcome**: Rebuilds in `/tmp/fc3-rexglue-build` with `--parallel 2` complete cleanly without OOM/SIGKILL.

---

## Task B — Physical Memory Allocation Failures (`MmAllocatePhysicalMemoryEx` / `PhysicalHeap::AllocRange`)

### Entry B1 — `BaseHeap::AllocRangeLocked` off-by-one `RoundUpPow2(high_address, alignment)`
- **Hypothesis**: `PhysicalHeap::AllocRange` was failing or spilling outside `[min_addr_range, max_addr_range]` because `BaseHeap::AllocRangeLocked` rounded the *inclusive* `high_address` UP with `rex::RoundUpPow2(high_address, alignment)` while also treating `high_page_number` inclusively (`available_page_count = high_page_number - low_page_number + 1`), unlike Xenia Canary.
- **Code Audited**:
  - Dunia allocators in `generated/default/FarCry3_recomp.76.cpp` (`sub_82343040`), `77.cpp` (`sub_823430C8`), `65.cpp`, `406.cpp` (`sub_82405458`).
  - `/tmp/fc3-rexglue-upstream/src/kernel/memory.cpp:1315` (`BaseHeap::AllocRangeLocked`).
- **Change**:
  - Changed `/tmp/fc3-rexglue-upstream/src/kernel/memory.cpp:1315` from `RoundUpPow2` expansion to `high_address = std::min(heap_base_ + (heap_size_ - 1), high_address);`.
  - Added regression unit test `"memory: MmAllocatePhysicalMemoryEx stays within inclusive max_addr_range"` in `/tmp/fc3-rexglue-upstream/tests/unit/kernel/memory_test.cpp`.
- **Outcome**:
  - Unit tests: `/tmp/fc3-rexglue-upstream/out/mac-arm64/unit_tests "[kernel][memory],[kernel][budget],[kernel][files],[gpu]"` passed (`26276 assertions in 190 test cases`).
  - Game logs (`FarCry3_023.log`, `FarCry3_024.log`): Earlier `0x0F254000` and `0x0F23D000` `AllocRange` failures disappeared. **1 `PhysicalHeap::AllocRange unable` warning remains during boot** — under investigation in Entry B2.

### Entry B2 — Page-aligned exclusive pool ceiling `max_addr_range = 0x19000000` vs Dunia exact-fit probes
- **Hypothesis**: The remaining failure (`FarCry3_024`/`026`/`027`: `p_low=19000000 p_high=19009000 size=0000A000`) failed because a general boot allocation (`min=0, max=0x19000000, size=0x20, protect=0x204`) spilled 1 page into `0x19000000` (`[19000000+00001000 st=3 pr=7]`), stealing the first page of Dunia's `[0x19000000..0x19009FFF]` sub-block. Meanwhile `0F301000`/`0F2D8000`/`0F2AB000` failures in `027.log` were legitimate `sub_82405458` coalescing probes hitting already-occupied (`st=3 pr=3`) neighbor pages. Also verified Task B's `AllocRange` failures are **not** the source of `kInvalidTexture` (`kInvalidTexture` fires at `00:54:48` on valid `[0x12000000..0x14B58000]` addresses before `00:54:52`).
- **Change**:
  - Updated `PhysicalHeap::AllocRange` (`/tmp/fc3-rexglue-upstream/src/kernel/memory.cpp`) so page-aligned upper bounds wider than an exact-fit probe (`(parent_high_address & (page_size_ - 1)) == 0 && parent_high_address > parent_low_address && (parent_high_address - parent_low_address) >= size`) are treated as exclusive `[low, high)` ceilings (`parent_high_address -= 1`), keeping `min=0, max=0x19000000` strictly below `0x19000000` while preserving Dunia's `max = base + size - page_size` exact-fit probes.
  - Added regression test `"memory: MmAllocatePhysicalMemoryEx respects exclusive ceiling vs exact-fit probe"` in `tests/unit/kernel/memory_test.cpp`.
- **Outcome**:
  - `unit_tests "[kernel][memory],[kernel][budget]"`: **All tests passed (932 assertions in 35 test cases)**.
  - `FarCry3_028.log` (`build/FarCry3.app`): `crossed_1900=0`, `PhysicalHeap::AllocRange unable=0`.

---

## Baseline GPU / Apple Silicon Fixes Ported From XeniOS (Pending Cleanup Verification)

To unblock live diagnostics of the white cage and Metal device loss, 4 XeniOS fixes were ported into `/tmp/fc3-rexglue-upstream`:
1. `src/gpu/xenos/pipeline/shader/spirv_translator.cpp`: Bounds-guard `LoadUint32FromSharedMemory` for `address_dwords_uint > (SharedMemory::kBufferSize >> 2) - 1` (returns `0`), preventing Metal `kIOGPUCommandBufferCallbackErrorInvalidResource` device loss.
2. `src/gpu/xenos/pipeline/shader/spirv_translator.cpp`: Scale XY by `float(1 << 20)` and set `W = 1.0f` in `rectangle_vertex_loop` when `kSysFlagWNotReciprocal && position_final.w == 0.0f`.
3. `src/gpu/xenos/primitive_processor.h/.cpp` & `vulkan/primitive_processor.cpp`: Enable `primitive_reset_always_enabled` on `VK_DRIVER_ID_MOLTENVK` and widen 16-bit index buffers containing `0xFFFF` vertex index to 32-bit.
4. `src/gpu/xenos/draw_state.cpp`: Floor `copy_dest_pitch / 32` for non-array EDRAM resolves.

Temporary diagnostic findings (from `FarCry3_022.log`..`024.log`):
- Even with temporary `allow_invalid_fetch_constants = true` (`FarCry3_023`/`024`), Jeep Escape (`autosave_slot1`) renders full 3D textures cleanly, whereas the Opening Cage (`autosave_slot3`) still renders solid white (`COPY #40` `base=13824000 fmt=26 k_16_16_16_16 num=2 bias=11 c0=00030000` saturates to `0xFFFFFFFF`, feeding `DRAW #2106` bloom -> `DRAW #2120` composite -> `147C0000` frontbuffer).
- Restored `resources/FarCry3.toml` to `resources/FarCry3.toml.bak` (`allow_invalid_fetch_constants` removed/false) to proceed step-by-step per protocol: B2 -> C -> D -> E -> F.

## December 8 verification

- Exit 137 indicates SIGKILL. System memory pressure and the 8 GB capacity support a memory-pressure hypothesis. The macOS unified log for December 7, 22:19–22:59 contains idle-exit kills, but no matching kill of the recorded hdiutil or diskimages-helper processes. The responsible process and reason are unconfirmed. The previous packager left a staging directory. Existing disk images were preserved.
- Re-ran the kernel memory and budget suites against the current SDK checkout. All 932 assertions passed across 35 cases. Saved the allocator and tests as `tools/rexglue-0.13.1-physical-heap.patch`.
- Added opt-in per-rejection diagnostics via `FC3_TRACE_REJECTED_FETCH`, rebuilt the Vulkan backend with two jobs and launched the build app with the bypass off. The cache receives raw type 0 on multiple valid-sized 2D surfaces, including 1280 × 704 RGBA surfaces at 0x147C0000 and 0x14B58000. Rejection occurs before host-format selection. Guest ownership or the producer of those invalid type bits is still unknown. Both Canary and XeniOS distinguish type 0 from a valid type 2 binding.
- The captured cage bloom input at draw 2106 in FarCry3_024.log has type 2, base 0x13824000 and format 26. Its producer, resolve 40, requests unsigned integer packing (number format 2) after applying exponent bias 11. Disassembling and cross-compiling the actual bundled 64-bit resolve SPIR-V confirms that format 26 unconditionally clamps to [0,1] and scales by 65535. Canary and XeniOS clamp unsigned integer outputs to [0,65535] and round directly. This is a verified conversion error. Its visual impact needs a controlled scene test.
- The packaging script previously replaced the existing DMG using mv. It now accepts a new output name on the same filesystem and atomically links the verified image into place. Existing destinations fail before staging. Bash syntax checked. No release packaging was invoked.
- The controlled unmodified-resolve run with the bypass off reached the opening cage at 01:15. The screenshot was solid white and the one-frame trace contained 2,412 draws and 66 copies. Resolve 41 reported four all-ones center samples and an all-ones sampled range. There were 27 distinct raw rejected descriptors across the run and zero reported physical AllocRange failures. The frontbuffer alias, an empty slot and compressed texture descriptors are distinguishable in the log. This rules out the two original allocator errors as a necessary condition for whiteout.
- A direct vkGetPhysicalDeviceFormatProperties query through the app's bundled MoltenVK confirmed sampled-image and linear filtering support for RGBA8 UNORM, BC1, BC3 and RGBA16 UNORM on this M1. RGBA16 UINT is sampleable without linear filtering. This check alone cannot establish that a descriptor points to initialized data.
- Changed only unsigned integer packing for the 64-bit RGBA16 full resolve, including the resolution-scaled variant. Both replacement compute modules pass spirv-val. A diagnostic run with the Khronos validation layer and Metal debug layer identified another independent issue, VUID-StandaloneSpirv-None-10684. The rectangle vertex shader reuses an ArrayStride-decorated uniform array as a Function variable. Updated the rectangle translator to request a distinct function-local array type, using the same builder convention as the existing register array. Compiled separately for a subsequent test.
- Vulkan validation also reported VUID-vkCmdCopyBuffer-pRegions-12482 with the bypass disabled. Two disjoint guest byte requests round to overlapping host pages. Updated upload batching to coalesce overlapping rounded page intervals. A regression covers two requests sharing a boundary page. The two-job SDK build completed and the GPU Xenos suite passed 154 assertions in 17 tests. Runtime validation of this candidate is pending. The full candidate SDK diff against 0.13.1 is saved under build/diagnostics/rexglue-vulkan-candidate.patch.
- Same M1, opening checkpoint and config, bypass off. The unsigned RGBA16 resolve change restored a visible textured cage, hands and camera during the same airplane dialogue. The corresponding copy at 0x13974000, fmt 26, num 2, bias 11 now returns non-uniform values (381CB819, 0008E81D, 801BD018, 0008881D). See build/diagnostics/cage-after-wide.png and cage-after.log. Captured a single Metal frame in /tmp/fc3-uint16-cage.gputrace. The visually confirmed app backend was copied to runtime/mac-arm64 for subsequent app builds.
- In the validation run, SPIR-V validation flagged a signed 16-bit extract using an unsigned input in the render-target transfer shader. Added the required bitcast and compiled successfully. Separately, occlusion-query validation reported that a query begun outside a render pass ended inside one and ended twice. End the render pass before ending the query and clear the active query before forcing submission during shutdown/disable. These are diagnostic candidates pending another validation run.
- The one-frame Metal capture contains the actual MoltenVK MSL for the resolve. Saved its text and the input SPIR-V as build/diagnostics/cage-resolve.metal and cage-resolve.spv. In case 26 the captured MSL tests number format 2, clamps to 65535 and uses scale 1, confirming the corrected branch survived Metal translation. The frame also shows the port credit.
- Cage draw 1721 requests slots 5 and 6 from the same fallback image view. The corresponding pixel shader 1AFEBF6D01947685 fetches them only in separate conditional branches within a loop. CPU-side descriptor preparation uses a static per-shader usage mask; a rejected binding therefore does not prove a fragment sampled it. Saved the guest shader disassembly, translated SPIR-V and SPIRV-Cross MSL under build/diagnostics.
- A later validation run logged one parent heap allocation failure. That log lacks bounds, so the new occurrence cannot be classified. The earlier 027 occupancy map records exact-address probes into live pages at 0F301000, 0F2D9000 and 0F2AB000. Added address bounds, size, alignment and protection to the deferred kernel error for subsequent runs. Counting legitimate occupied-page probes separately needs a decision for the literal zero-failure release criterion.
- Repeated the opening-to-cage test with the Vulkan upload, rectangle array, signed extract and query fixes. The textured cage is visible again. The log confirms Khronos validation and Metal API Validation. Through the captured cage frame there were zero Vulkan errors, zero VK_ERROR_DEVICE_LOST entries, eight rate-limited invalid texture warnings and one allocation failure. Offline spirv-val accepted all 556 Vulkan shader modules checked. The test process was stopped after the cage. See build/diagnostics/cage-validation.png and cage-validation.log.
- The updated kernel diagnostic build passed 932 assertions across 35 kernel tests. The candidate Vulkan backend and its test changes are now in tools/rexglue-0.13.1-vulkan.patch. All three SDK patches apply against 0834472ee354e10b90555019c89a921dc14369f0. The ten-minute gameplay run, frame-time measurements and a new release DMG are pending.
- The final two-job CMake app rebuild completed. Both staged runtime dylibs match runtime/mac-arm64 byte-for-byte and pass individual codesign verification. The last rebuild adds allocation error detail to the kernel. The validated GPU binary is identical. No packaging command was run.

---

## Performance & Audio Investigation (FPS Lag + Choppy/Machiny Audio)

### Baseline (Unmodified `resources/FarCry3.toml`: `rt_path="fbo"`, `readback_resolve="full"`, `direct_host_resolve=false`, `async_shader_compilation=false`, `force_stereo=true`)
- **Measurements**:
  - `FarCry3_033.log` (`STORY` menu): `Total swaps=670`, `swaps 300..669`: **Avg=14.70 FPS (68.01 ms)**, Med=14.64 FPS (68.29 ms), p95=70.82 ms, 1%Low=13.87 FPS (72.08 ms), Max=74.73 ms.
  - `FarCry3_base3d.log` (`PRESS START` screen): `Total swaps=1231`, `Tail N=200`: **Avg=11.84 FPS (84.47 ms)**, Med=15.58 FPS (64.18 ms), p95=244.87 ms, 1%Low=3.28 FPS (304.67 ms), Max=481.55 ms.
- **CPU/GPU Profiling (`/tmp/fc3-baseline.sample`, `/tmp/fc3-baseline-3d.sample`)**:
  - `GPU Commands` thread: **997 / 1016 samples (~98%)** in `VulkanCommandProcessor::IssueCopyReadbackResolvePath()`, of which **857 samples** wait synchronously in `AwaitAllQueueOperationsCompletion() -> vkWaitForFences()` and `36` in `_platform_memmove`.
  - In menu sample `/tmp/fc3-baseline.sample`: `525 / 626` GPU samples in `IssueCopyReadbackResolvePath -> vkWaitForFences`, `16` samples in `MVKMetalCompiler::compile` (synchronous shader compilation stalls).
  - Guest PPC `Core_1`: **534 samples** in `sub_83657888` (`db16cyc` GPU fence spin-wait called by `sub_8365B868`), proving CPU render threads are GPU-stalled.
  - Guest audio threads (`Dare::AudioRender`, `Dare::XMAStream`, `Dare::SoundProp`) idle mostly in `KeDelayExecutionThread` while `Audio Worker` feeds XAudio2 callbacks; `AudioSystem::GetStats()` telemetry not yet enabled to measure exact CoreAudio underrun rate.

### Entry P1 — Disable forced `readback_resolve = "full"` (`readback_resolve = "none"`)
- **Hypothesis**: `[gpu.xenos] readback_resolve = "full"` (leftover diagnostic config from before the `resolve_full_64bpp_cs` uint16 fix) forces every EDRAM resolve through `IssueCopyReadbackResolvePath() -> AwaitAllQueueOperationsCompletion() -> vkWaitForFences()`, causing 84–98% GPU thread stall time and capping frame rate around ~14–15 FPS. Changing `readback_resolve` to `"none"` should eliminate synchronous CPU/GPU fence stalls on resolves; we must verify whether textured cage rendering and scene lighting remain intact.
- **Change**: Set `readback_resolve = "none"` in `resources/FarCry3.toml` (only change).
- **Outcome**: `FarCry3_p1.log` (`readback=none`): `Avg=24.03 FPS (41.62 ms)`, `Med=24.48 FPS`, `p95=44.44 ms`, `1%Low=16.59 FPS (60.27 ms)`, `Max=283.11 ms` (doubled from `11.84 FPS` baseline). `/tmp/fc3-p1.sample` shows `IssueCopyReadbackResolvePath` gone, replaced by **521/942 GPU thread samples** blocked in `VulkanCommandProcessor::BeginSubmission() -> CheckSubmissionFenceAndDeviceLoss() -> vkWaitForFences()` and **252/942** in `IssueSwap -> EndSubmission() -> vkQueueSubmit()` (`MVKCommandBuffer::submit`). Next: enable `direct_host_resolve = true` (`readback_resolve` stays `"none"`), since `direct_host_resolve = false` still forces EDRAM dump + compute resolve + texture re-upload on resolves.

### Entry P2 — Re-enable `direct_host_resolve = true`
- **Hypothesis**: `[gpu.xenos] direct_host_resolve = false` (also left over from pre-fix diagnostics) forces every `RenderTargetCache::Resolve` on `fbo` to bypass `TryDirectResolve` and execute `DumpRenderTargets` + compute resolve + texture upload, creating heavy GPU work and multiple mid-frame submissions that stall `BeginSubmission() -> vkWaitForFences()` and `vkQueueSubmit()`. Re-enabling `direct_host_resolve = true` allows direct host resolves into textures, dramatically cutting GPU time per frame.
- **Change**: Set `direct_host_resolve = true` in `resources/FarCry3.toml` (keeping `readback_resolve = "none"`, `async_shader_compilation = false`).
- **Outcome**: `FarCry3_p2.log` (`direct_resolve=true, readback=none`): Menu/UI frames improved from `41.6 ms` to **`Med=28.87 FPS (34.63 ms)`**, then dropped to `~180–210 ms` (`Avg=13.97 FPS, 1%Low=2.44 FPS, Max=768.80 ms`) after loading past `XamVoiceSetMicArrayIdleUsers` (`swap 1612+`, entering 3D scene). `/tmp/fc3-p2.sample` exposes **three major bottlenecks**:
  1. `async_shader_compilation=false` caused `289–768 ms` stalls while compiling new 3D pipelines.
  2. `PresentThread` (`VulkanPresenter::DriverPaintAndPresent`) acquires `vulkan_device_->AcquireQueue(GraphicsCompute, 0)` mutex across `vkQueueSubmit()`, inside which MoltenVK synchronously runs `getCAMetalDrawable() -> [CAMetalLayer nextDrawable]` (**288/1033** `PresentThread` samples sleeping in `semaphore_timedwait_trap`), freezing `GPU Commands` (`EndSubmission()` -> `std::recursive_mutex::lock()` blocked **249/1033** samples = 24% of GPU thread!).
  3. Synchronous MoltenVK command encoding (`307 + 87 = 394/1033` samples inside `vkQueueSubmit -> MVKCommandEncoder::encode()`) + background window presentation overhead.

### Entry P3 — Enable `async_shader_compilation = true`
- **Hypothesis**: Setting `async_shader_compilation = true` moves pipeline/SPIR-V/Metal compilation off the `GPU Commands` thread onto `VulkanPipelineCache` creation threads, removing the `289–768 ms` scene-entry compilation spikes and helping stabilize frame times toward 30 FPS.
- **Change**: Set `async_shader_compilation = true` in `resources/FarCry3.toml` (only change; keeping `rt_path="fbo"`, `readback_resolve="none"`, `direct_host_resolve=true`, `force_stereo=true`).
- **Outcome**: `FarCry3_p3.log` reached the opening 3D beach cutscene cleanly with full textures (`/tmp/fc3-p3.png`). `swaps 1501..1600`: **Avg=27.77 FPS (36.0 ms), Med=29.54 FPS (33.9 ms), p95=50.6 ms, Max=52.9 ms**; `swaps 1701..1800`: **Avg=25.87 FPS (38.7 ms), Med=29.21 FPS (34.2 ms)**; tail `N=250` including a scene/Bink transition window (`swaps 1601..1700`, `15.13 FPS`, `Max=291.31 ms`): `Avg=20.30 FPS, Med=28.54 FPS (35.04 ms), 1%Low=5.86 FPS (170.78 ms)`. `/tmp/fc3-p3.sample` shows `vkWaitForFences` and `sub_83657888` GPU spin-wait completely gone, while `GPU Commands` still spends `172/932` (18.5%) samples in `WAIT_REG_MEM -> SleepFor -> nanosleep` and `180/932` (19.3%) in `EndSubmission -> vkQueueSubmit`, and steady `33.9–34.2 ms` frames miss 60 Hz VSync (`33.3 ms`) to `50–54 ms` (`33.3 + 16.7 ms`).
- **Audio Telemetry (`FarCry3_audio0.log`, `FC3_AUDIO_STATS=1`)**:
  - Menu/UI (`02:24:50..02:25:07`): `streams=1 queued=7 underruns=2039 latency_us=41.5 ms` (**0 new underruns** over 17 seconds).
  - Opening Bink cutscene (`02:25:08..02:25:44`): `streams=2 queued=7 underruns` grows by `+188/s` (`48000/256` from empty secondary XAudio2 stream 2), while `src/opening_audio.cpp` (`OpeningSound::DrawFrame`) pushes `33.3 ms` (`1600` samples) per `BinkDoFrame` call — causing `17–35+ ms` silence gaps on any `50+ ms` frame (`p95=50.79 ms` at P3, and continuous chopping/robotic stuttering at the `11–14 FPS` baseline!).

### Entry P4 — Asynchronous MoltenVK queue submissions (`MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0`)
- **Hypothesis**: MoltenVK defaults to `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=1`, encoding all Metal render/blit/compute passes synchronously on the caller's thread inside `vkQueueSubmit()` (`19.3%` of `GPU Commands` in P3, plus blocking `PresentThread` with `AcquireQueue` mutex held). Setting `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0` offloads Metal encoding to MoltenVK's queue thread, reducing `GPU Commands` critical-path latency so frames consistently clear the `33.3 ms` 2-vblank deadline instead of slipping to `50.8 ms`.
- **Change**: Run with `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0` (env var test only).
- **Outcome**: **Rejected (regressed)**. `FarCry3_p4.log`: `Avg=24.02 FPS (41.63 ms)`, `Med=24.50 FPS (40.82 ms)`. `/tmp/fc3-p4.sample` shows why: with `SYNCHRONOUS_QUEUE_SUBMITS=0`, MoltenVK serializes all `vkQueueSubmit` calls onto a single GCD queue thread, so `PresentThread`'s swapchain `[CAMetalLayer nextDrawable]` wait (`269` samples) stalls MoltenVK's single queue thread, blocking `GPU Commands` inside `BeginSubmission() -> vkWaitForFences()` (`779/942` samples). Keep `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS` unset (default `1`).

### Entry P5 — Measure Open-World Gameplay (`autosave_slot1.sav`) + `occlusion_query_enable` / `WAIT_REG_MEM` / VSync Analysis
- **Hypothesis**: Earlier P3/P4 runs loaded `autosave_slot3.sav` (opening beach Bink movie + cage). We must also measure active 3D open-world gameplay (`autosave_slot1.sav`) FPS, GPU/CPU sample, and `AudioSystem` underruns (`FC3_AUDIO_STATS=1`) with P3 config (`rt_path="fbo"`, `readback_resolve="none"`, `direct_host_resolve=true`, `async_shader_compilation=true`) before tuning `WAIT_REG_MEM` / `occlusion_query_enable` / VBlank pacing / audio buffering.
- **Change**: Benchmark isolated copy `/tmp/fc3-jeep-test` (containing `autosave_slot1.sav` only) with P3 `resources/FarCry3.toml`.
- **Outcome**: Note: `--user_directory` is ignored by ReXGlue 0.13.1 (`app.root` is forced to `~/Library/Application Support/FarCry3` in `src/main.cpp`). Both `task-1321` and `task-1336` held on the heavy `PRESS START` shader background (`swaps 501..2209`), measuring a deterministic **`Avg=24.03 FPS (41.62 ms), Med=24.55 FPS (40.74 ms), p95=44.87 ms`** with **`576/969` GPU thread samples** blocked in `BeginSubmission -> vkWaitForFences` and **`259` `PresentThread` samples** in `[CAMetalLayer nextDrawable]`. Meanwhile `FC3_AUDIO_STATS` caught a `+64` frame (`341 ms`) audio underrun burst at `02:32:57` during a CPU/frame hitch (`underruns` jumped `+218` in 1s vs the idle stream's `+188/s`, dropping `latency_us` from `47.6 ms` to `39.5 ms`), proving `max_queued_frames = 8` (`42.6 ms`) is too tight for transient hitches on macOS.

### Entry P6 — Disable host occlusion query pipeline stalls (`occlusion_query_enable = false`)
- **Hypothesis**: `VulkanCommandProcessor::EndGuestOcclusionQuery()` (`command_processor.cpp:4707-4712`) calls `EndRenderPass()`, `EndSubmission(false)`, and `AwaitAllQueueOperationsCompletion()` (`vkWaitForFences`) mid-frame on every guest occlusion query. Disabling `occlusion_query_enable = false` (matching XeniOS's fast occlusion query policy) removes mid-frame GPU queue drains and render-pass splits.
- **Change**: Add `occlusion_query_enable = false` under `[gpu.xenos]` in `resources/FarCry3.toml` (only change).
- **Outcome**: **No material gain on Press Start (`40.74 ms -> 40.53 ms`, `Med=24.67 FPS`)**. Reverted `occlusion_query_enable` back to default (`true`) before profiling MoltenVK frame timings (`MVK_CONFIG_PERFORMANCE_TRACKING=1`) to separate GPU execution time from CPU/swapchain waits.
  - Note: `MVK_CONFIG_PERFORMANCE_TRACKING=1` crashed inside `libMoltenVK.dylib` (`SIGSEGV`) at device creation, so we test `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0` and runtime settings directly.

### Entry P7 — Test disabling Metal3 argument buffers (`MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0`)
- **Hypothesis**: MoltenVK enables Metal3 argument buffers by default (`Descriptor sets binding resources using Metal3 argument buffers`). On M1, `vkUpdateDescriptorSets -> writeDescriptorSetCPUBufferDispatch -> MVKImageViewPlane::getMTLTexture -> parentTexture -> objc_opt_isKindOfClass` and argument buffer residency tracking (`IOGPUResourceGroupUpdateResources -> iokit_user_client_trap`) showed up in both `GPU Commands` and `Top of Stack`. Testing `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0` checks whether direct Metal slot binding reduces `vkQueueSubmit` / GPU wait time on `PRESS START` (`40.5 ms` baseline).
- **Change**: Run with `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0` (env var only).
- **Outcome**: **Rejected (catastrophic regression)**. Without Metal argument buffers, loading 873 cached pipelines stalled for 54 seconds (`02:36:44 -> 02:37:38`, `Total swaps=0`). Argument buffers must stay enabled.
  - Note: `FarCry3_p7.log` confirmed `Apple M1` / MoltenVK advertises `VK_EXT_fragment_shader_interlock v1`.

### Entry P8 — Test `render_target_path = "fsi"` (`VK_EXT_fragment_shader_interlock`) vs `"fbo"`
- **Hypothesis**: Earlier `resources/FarCry3.toml` switched `render_target_path` from `"fsi"` to `"fbo"` before the uint16 resolve fix. On `"fbo"`, `PRESS START` spends `68` samples in `MVKCommandEncoder::beginRendering()` and `61` in `MVKCmdDispatch::encode()` and stalls `576` samples in `vkWaitForFences` at `24.6 FPS` (`40.5 ms`) due to render-pass splits and EDRAM transfers. Since M1 MoltenVK supports `VK_EXT_fragment_shader_interlock v1`, testing `"fsi"` will measure whether FSI eliminates pass-split overhead or introduces fragment-interlock GPU cost/visual issues.
- **Change**: Set `render_target_path = "fsi"` in `resources/FarCry3.toml` (only change).
- **Outcome**: **Rejected (hung/stalled on pipeline compilation/init with `streams=0, swaps=0`)**. Reverted `render_target_path = "fbo"` immediately.

### Entry P9 — Test `--gpu.vsync=false --gpu.frame_limit=30.0` (60 Hz VBlank quantization check)
- **Hypothesis**: On `fbo` (`readback_resolve="none"`, `direct_host_resolve=true`, `async_shader_compilation=true`), active gameplay/cutscene ran at **`Med = 29.5–29.9 FPS (33.5–34.0 ms)`** with **`p95 = 50.8 ms`**, while `PRESS START` ran at **`24.6 FPS (40.5 ms)`**. Disabling host VSync (`--gpu.vsync=false --gpu.frame_limit=30.0`) tests whether 60 Hz VBlank quantization / `nanosleep` jitter is the primary bottleneck on `PRESS START`.
- **Change**: Ran `/tmp/fc3-p9-3d` with `--gpu.vsync=false --gpu.frame_limit=30.0` on `PRESS START` screen (`/tmp/fc3-p9-3d.png`, `/tmp/fc3-p9-3d.out`, `/tmp/fc3-p9-3d.sample`).
- **Outcome**: Rejected as insufficient alone. `PRESS START` stayed nearly identical at `Total swaps=2451`, `swaps 1001..2200`: **`Avg=24.88 FPS (40.20 ms), Med=24.94 FPS (40.10 ms), p95=40.90 ms, 1%Low=24.23 FPS (41.27 ms), Max=44.38 ms`**; `last 250`: `Avg=23.54 FPS (42.49 ms), Med=24.59 FPS (40.67 ms)`. `/tmp/fc3-p9-3d.sample` shows `PresentLoop` spent **`170/182` active samples** blocked inside `DriverPaintAndPresent -> vkQueueSubmit -> MVKPresentableSwapchainImage::getCAMetalDrawable -> -[CAMetalLayer nextDrawable] -> semaphore_timedwait_trap`, while `GPU Commands` spent **`473/876`** in `BeginSubmission -> vkWaitForFences` and **`246/876`** in `IssueSwap -> EndSubmission -> vkQueueSubmit`. ### Entry P10 — Test Non-HiDPI `1x` Swapchain (`1440x900` vs `2880x1800` Retina)
- **Hypothesis**: Disabling `SDL_WINDOW_HIGH_PIXEL_DENSITY` shrinks the `CAMetalLayer` swapchain from `2880x1800` (5.18M px) to `1440x900` (1.30M px, 4x less fillrate), testing whether swapchain pixel fillrate causes the `25.0 FPS (40 ms)` ceiling and `nextDrawable` stalls on `PRESS START`.
- **Change**: Removed `SDL_WINDOW_HIGH_PIXEL_DENSITY` in `/tmp/fc3-rexglue-upstream/src/ui/sdl3/sdl3_ui_driver.cpp:485`, rebuilt `rexui-sdl3`, staged & codesigned `librexui-sdl3.dylib`.
- **Outcome**: Rejected (no FPS gain on `PRESS START`). Confirmed `Created 3 swapchain images with size (1440, 900) and contents scale 1.0`, yet `swaps 501..end` stayed **`Avg=24.89 FPS (40.18 ms), Med=25.03 FPS (39.95 ms), p95=40.97 ms`** (`swaps 1001..end` `Avg=25.12 FPS, Med=25.02 FPS`). `/tmp/fc3-p10.sample` still shows `GPU Commands` spending **`310/561` (55%)** in `BeginSubmission -> vkWaitForFences` + **`150/561` (27%)** in `EndSubmission -> vkQueueSubmit`, and `PresentLoop` spending **`134/143` (94%)** active samples in `[CAMetalLayer nextDrawable] -> semaphore_timedwait_trap`. Reverted `sdl3_ui_driver.cpp`. Next: inspect why `Return` stayed on `PRESS START` and test **`SleepFor` (`mach_wait_until`) / App Nap / `WAIT_REG_MEM`** + **3D open-world gameplay (`autosave_slot1`)**.

### Entry P11 — Measure Open-World 3D Gameplay (`autosave_slot1.sav`) + Replace POSIX `nanosleep` with `mach_wait_until` in `SleepFor`
- **Hypothesis**: Fixed menu automation (`/tmp/fc3-activate` + `Return` for Start + `Space` for `A` -> `Continue` on `AUTOSAVE 1`). In baseline 3D gameplay (`/tmp/fc3-3d-base.out`, `/tmp/fc3-3d-base.sample`), `GPU Commands` spent **`140/481` (29.1%)** in `WAIT_REG_MEM -> SleepFor -> nanosleep` and frames ran at `swaps 1251..1493`: **`Avg=23.65 FPS (42.28 ms), Med=28.83 FPS (34.69 ms), p95=67.46 ms, 1%Low=9.63 FPS`**, while loading/transition spiked audio underruns `+85` extra frames in 1s (`4234 -> 5827`). Replacing POSIX `nanosleep` in `rex::platform::SleepFor` with Mach `mach_wait_until` (`REX_PLATFORM_MAC`) removes timer-coalescing slack across `WAIT_REG_MEM`, `GPU VSync`, and kernel sleeps.
- **Change**: Updated `rex::platform::SleepFor` in `/tmp/fc3-rexglue-upstream/src/base/threading_posix.cpp` to use `mach_wait_until(mach_absolute_time() + ns)` on `REX_PLATFORM_MAC`, rebuilt `rexbase`, staged & codesigned `librexbase.dylib`.
- **Outcome**: **Improved 3D gameplay (`autosave_slot1` beach cutscene `/tmp/fc3-p11.png`)**: `swaps 1501..1676` improved from `Avg=23.65 -> 26.00 FPS (38.46 ms)`, **`Med=28.83 -> 29.67 FPS (33.71 ms)`**, and **`p95=67.46 -> 54.28 ms`**. However, `Med=33.71 ms` still misses 60 Hz VSync (`33.33 ms`) by `0.38 ms` onto `50–54 ms`, and `/tmp/fc3-p11.sample` still shows **`165/546` (30.2%)** in `WAIT_REG_MEM -> SleepFor -> mach_wait_until` and **`113/546` (20.7%)** in `EndSubmission -> vkQueueSubmit`. Next: test **`--gpu.vsync=false --gpu.frame_limit=30.0`** on active 3D gameplay + inspect `WAIT_REG_MEM` / VBlank pacing + `App Nap` opt-out.

### Entry P12 — Test `--gpu.vsync=false --gpu.frame_limit=30.0` in Open-World 3D Gameplay (`autosave_slot1`)
- **Hypothesis**: With `mach_wait_until` (`P11`), 3D gameplay `Med=33.71 ms` barely missed 60 Hz VSync (`33.33 ms`) into `50–54 ms`. Disabling host VSync with a `30.0 FPS` cap should prevent 60 Hz vblank quantization from turning `33.7 ms` frames into `50 ms` hitches.
- **Change**: Ran `FarCry3` with `--gpu.vsync=false --gpu.frame_limit=30.0` into `autosave_slot1` beach scene (`/tmp/fc3-p12.out`, `/tmp/fc3-p12.png`, `/tmp/fc3-p12.sample`).
- **Outcome**: Eliminated the 60 Hz VBlank cliff (`p95=54.28 ms -> 38.01 ms`, `1%Low=7.55 -> 21.74 FPS`), and improved `Avg=26.00 -> 27.40 FPS` (`swaps 1751..1828`), EXCEPT `Med` shifted from `33.71 ms (29.67 FPS)` to `36.12 ms (27.69 FPS)`. Next: check `frame_limit` implementation (`xenos_graphics_driver_base.cpp`) and test `--gpu.vsync=false` without `--gpu.frame_limit=30.0` + `occlusion_query_enable=false` in 3D gameplay.

### Entry P13 — Test `occlusion_query_enable = false` in 3D Open-World (`autosave_slot1`)
- **Hypothesis**: XeniOS keeps occlusion queries at `fast` (`beaa8f2`) because strict occlusion queries stall the command processor waiting on the GPU (`EndGuestOcclusionQuery -> AwaitAllQueueOperationsCompletion()`). Testing `--gpu.xenos.occlusion_query_enable=false` in live 3D open-world (`autosave_slot1` beach) isolates occlusion query flush overhead.
- **Change**: Ran `FarCry3` with `--gpu.xenos.occlusion_query_enable=false` into `autosave_slot1` beach (`/tmp/fc3-p13.out`, `/tmp/fc3-p13.png`, `/tmp/fc3-p13.sample`).
- **Outcome**: Minimal change (`swaps 1501..1750` `Med=29.30 FPS (34.13 ms)`, `1751..1793` `Avg=27.17 FPS, Med=29.65 FPS (33.73 ms), p95=53.30 ms` vs `P11` `Med=29.67 FPS (33.71 ms), p95=54.28 ms`). Frame delta trace reveals `32.7–34.9 ms` frames periodically snapping to `47–54 ms` (missed 3rd 60 Hz vblank by `< 1.5 ms`), while `GPU Commands` spends `30.2%` in `WAIT_REG_MEM` and `20.7%` encoding Metal synchronously inside `IssueSwap -> EndSubmission -> vkQueueSubmit`. Next: test **`MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0`** + check `frame_limit` & `WAIT_REG_MEM` wakeup pacing in 3D gameplay.

### Entry P14 — Test `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0` in 3D Open-World (`autosave_slot1`)
- **Hypothesis**: In 3D gameplay (`P11`), `PresentLoop` had zero `nextDrawable` stalls (`0` samples), and `GPU Commands` spent `20.7%` encoding Metal synchronously inside `EndSubmission -> vkQueueSubmit`. Setting `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0` offloads Metal encoding to MoltenVK's GCD worker queue.
- **Change**: Ran `FarCry3` with `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0` into `autosave_slot1` beach (`/tmp/fc3-p14.out`, `/tmp/fc3-p14.sample`).
- **Outcome**: Rejected (slightly slower than default synchronous submits). `swaps 1501..1750` `Avg=23.75 FPS, Med=29.17 FPS (34.28 ms)`, `1751..1797` `Avg=27.09 FPS, Med=29.05 FPS (34.43 ms), p95=49.77 ms` vs `P11` `Med=29.67 FPS (33.71 ms)`. Next: isolate `--gpu.vsync=false` WITHOUT `--gpu.frame_limit=30.0` (which caused P12's uniform `36.1 ms` frames).

### Entry P15 — Test `--gpu.vsync=false` Alone (No `frame_limit`) in 3D Open-World (`autosave_slot1`)
- **Hypothesis**: Dropping `--gpu.frame_limit=30.0` while keeping `--gpu.vsync=false` isolates whether host VSync (`60 Hz` quantization) or `frame_limit` caused P12's `36.1 ms` frame pacing.
- **Change**: Ran `FarCry3 --gpu.vsync=false` into `autosave_slot1` beach (`/tmp/fc3-p15.out`, `/tmp/fc3-p15.png`, `/tmp/fc3-p15.sample`).
- **Outcome**: Produced more total swaps in the same runtime (`1969` vs `1677` in P11) and eliminated 60 Hz `50 ms` VSync spikes across the exact same `swaps 1520..1675` beach window: **`Avg=27.18 FPS (36.79 ms), Med=27.07 FPS (36.94 ms), p95=38.19 ms, Max=38.95 ms`** (vs P11 `vsync=true`: `Avg=26.28 FPS (38.05 ms), Med=29.69 FPS (33.68 ms), p95=52.23 ms`). This proves the game's true unquantized frame time in the 3D beach scene is `~36.8 ms` (`27.2 FPS`) — roughly **`3.5 ms` over the `33.33 ms` (30 FPS) budget** — which 60 Hz triple-buffered VSync merely hid by bunching frames into `[33.3, 33.3, 33.3, 50.0] ms`. Next: inspect `Core_0`, `Core_1`, and `GPU Commands` in `/tmp/fc3-p16.sample` to cut `36.8 ms -> <= 33.0 ms`.

### Entry P16 — Rebuild All 436 `FarCry3_recomp` Files at `-O3` (Were Built at `-O1`)
- **Hypothesis**: `/Volumes/Zebronics/FarCryMacOS/build/CMakeCache.txt` had `REXGLUE_RECOMP_OPTIMIZATION=O1`, appending `-O1` after `-O3` on all 436 recompiled PPC C++ files. Meanwhile `-O1` `Core_0` (`68%`) and `Core_1` (`79%`) were heavily active in `/tmp/fc3-p15.sample`. Reconfiguring with `-DREXGLUE_RECOMP_OPTIMIZATION=O3` and rebuilding with `--parallel 2` eliminates `-O1` overhead on guest threads.
- **Change**: Reconfigured `build/` with `-DREXGLUE_RECOMP_OPTIMIZATION=O3` (verified `-O3` in `FarCry3_recompiled.dir/flags.make`), rebuilt `FarCry3` (`--parallel 2`, zero OOM), re-staged & codesigned patched `.dylib`s (`/tmp/fc3-p16.out`, `/tmp/fc3-p16.png`, `/tmp/fc3-p16.sample`).
- **Outcome**: Reduced guest CPU load (`Core_0` active dropped `68% -> 50%`, `Core_1` `79% -> 70%`) and brought 3D beach window (`swaps 1251..1500`) to **`Avg=27.52 FPS (36.33 ms), Med=29.48 FPS (33.92 ms), p95=50.32 ms, 1%Low=19.29 FPS`** (`swaps 1501..1750` included `1123 ms` `sample` attach pause). Still shows `46.5–50.3 ms` VSync snaps (`Med=33.9 ms > 33.33 ms`) and `PRESS START` unchanged at `40.45 ms`. Next: test `--gpu.vsync=false` on the `-O3` build to measure true unthrottled `-O3` frame time without 60 Hz VSync quantization.

### Entry P17 — Test `--gpu.vsync=false` on `-O3` Build (`autosave_slot1`)
- **Hypothesis**: Measure unthrottled `-O3` frame time without 60 Hz VSync quantization (`/tmp/fc3-p17.out`, `/tmp/fc3-p17.png`, `/tmp/fc3-p17.sample`).
- **Change**: Ran `-O3` `FarCry3 --gpu.vsync=false` into `autosave_slot1`.
- **Outcome**: Sample trace (`/tmp/fc3-p17.sample`) revealed that `swaps 1500..1900` (`autosave_slot1` beach toast) is actually the **software-decoded 52-second `1280x720` Bink opening movie** (`Core_1` `335/480` = 70% inside `BinkDoFrame` `sub_83DE5860 -> sub_83DEB8D8`), while `GPU Commands` was 54% idle! During Bink, `swaps 1501..1750` ran at `Avg=25.78 FPS (38.78 ms), Med=27.07 FPS (36.94 ms), p95=38.85 ms` (`vsync=true` P16 had `Med=29.48 FPS (33.92 ms)`). Next: run past the 52s Bink opening (`t=95..130s`) to measure **actual in-engine 3D gameplay FPS** in Vaas's cage / escape.

### Entry P18 — Extended `-O3` Run (`t=125s`, `autosave_slot1`) & `vblank_rate` Investigation
- **Hypothesis**: Measure sustained frame pacing across the full opening Bink into live 3D engine gameplay (`t=125s`), and check why `Med=33.8–34.0 ms` repeatedly misses 60 Hz VSync (`33.33 ms`) to `50.5 ms`.
- **Change**: Ran `-O3` `FarCry3` for 125s (`/tmp/fc3-p18.out`, `/tmp/fc3-p18.png` at parachute near end of 52s Bink, `/tmp/fc3-p18.sample`).
- **Outcome**: Sustained 1000-swap window (`1751..2750`) ran **`Avg=27.62–27.88 FPS, Med=29.42–29.60 FPS (33.78–33.99 ms), p95=50.49–50.83 ms, 1%Low=18.89–18.99 FPS`** with zero Vulkan validation errors and zero device loss. `PresentLoop` shows `36/43` active samples waiting on `AcquireQueue(GraphicsCompute, 0)`, and `GPU VSync` wakeup latency puts `60.0 Hz` guest VBlank just over `33.33 ms` (`33.8 ms`), causing ~1 in 5 frames to snap to the 3rd display VBlank (`50.5 ms`). Next: test `--gpu.vblank_rate=62.0` (`16.13 ms` / `32.26 ms` guest VBlank) and run past frame 1557 (`t=145s`) into Vaas's live 3D cage scene.

### Entry P19 — Test `--gpu.vblank_rate=62.0` + Measure Live 3D Vaas's Cage (`swaps 3001..3073`)
- **Hypothesis**: Testing `--gpu.vblank_rate=62.0` tests if 60 Hz guest VBlank wakeup latency caused `50 ms` VSync snaps; running to `t=145s` captures actual live 3D engine rendering past the 52s opening Bink.
- **Change**: Ran `-O3` `FarCry3 --gpu.vblank_rate=62.0` for 145s (`/tmp/fc3-p19.out`, `/tmp/fc3-p19.png` in Vaas's textured cage, `/tmp/fc3-p19.sample`).
- **Outcome**:
  1. During Bink (`swaps 1751..2750`), `--gpu.vblank_rate=62.0` lowered median frame delta to `32.82–33.03 ms` (`30.29–30.47 FPS`), yet `Avg=27.68–27.88 FPS` and `p95=50.3 ms` stayed unchanged.
  2. **Critical discovery**: Upon entering **live 3D in-engine rendering (Vaas's Cage, `swaps 3001..3073`)**, FPS collapsed to **`Avg=5.42 FPS (184.41 ms), Med=5.62 FPS (178.04 ms)`**. `/tmp/fc3-p19.sample` shows `Core_1` spinning `515/535` (96%) in **`sub_83657888`** (GPU busy wait), `PresentLoop` blocked `119/535` (22%) in **`[CAMetalLayer nextDrawable]`**, and `GPU Commands` spending `265/535` (50%) in **`OnPrimaryBufferEnd -> EndSubmission`** (`62/535` waiting on `AcquireQueue(GraphicsCompute, 0)` + `200+` inside **`vkQueueSubmit -> MVKCommandEncoder::encode`**) and `270/535` in `ExecutePrimaryBuffer`.
  - Next: instrument per-frame `draws`, `submits`, `acquire_us`, `vksubmit_us`, `fence_us` under `FC3_FRAME_TIMES=1` to isolate CPU Metal encoding vs M1 GPU execution vs queue contention in Vaas's Cage.

### Entry P20 — Instrumented Live 3D Vaas's Cage Telemetry (`FC3_FRAME_TIMES=1`, `swaps 2990..3127`)
- **Hypothesis**: Measure per-frame `draws`, `copies`, `submits`, `AcquireQueue` wait (`acq` us), `vkQueueSubmit` CPU time (`vksub` us), and `vkWaitForFences` wait (`fence` us) across Bink (`1500..2900`) and Live 3D Vaas's Cage (`2990..3127`) to separate CPU encoding, queue contention, and M1 GPU execution.
- **Change**: Added `FC3_FRAME_TIMES=1` per-swap counters to `librexgpu-xenos-vulkan.dylib` and ran 145s with `--gpu.vblank_rate=62.0` (`/tmp/fc3-p20.out`, `/tmp/fc3-p20.png`, `/tmp/fc3-p20.sample`).
- **Outcome**:
  - **Bink (`1500..2900`)**: `draws=288 med`, `copies=0`, `submits=3`, `acq=0 us med`, `vksub=2.91 ms med`, `fence=22.31 ms med` -> `Med=30.43 FPS (32.87 ms)`.
  - **Live 3D Vaas's Cage (`2990..3127`)**: `Avg=6.92 FPS (144.57 ms), Med=5.74 FPS (174.18 ms), p95=212.63 ms`, `draws=2088 med (2622 max)`, `copies=0`, `submits=3 med` — splitting into two steady regimes:
    - Contention-free frames (`3068..3096`, `3124..3127`): **`acq=0`, `vksub=13.5–19.2 ms`**, yet **`fence=128–159 ms`** (`vkWaitForFences` waiting ~150 ms on M1 GPU!).
    - Contention frames (`3098..3121`): `PresentLoop` held `AcquireQueue` inside `vkQueueSubmit -> beginMetalRenderPass -> [CAMetalLayer nextDrawable] -> semaphore_timedwait_trap` (`207/898` samples), shifting ~45–75 ms into `acq` (`142/898` samples) and `vksub` (`67–110 ms`) while `fence=0`.
  - Conclusion: Queue contention shifts where the wait is observed, while **underlying M1 GPU execution time in live 3D Vaas's Cage is ~150 ms per frame** (with 2088 draws and only `vksub=14 ms` CPU encoding). Zero validation errors, zero device loss, crisp Vaas's Cage render. Next: isolate why M1 GPU execution takes ~150 ms for ~2100 draws (inspect occlusion queries, `native_2x_msaa`, HiDPI swapchain size, `readback_memexport`, `direct_host_resolve`, and XeniOS/MoltenVK RT/blit work per frame).

### Entry P21 — Test `--gpu.xenos.occlusion_query_enable=false` + Per-Command Breakdown in Live 3D Vaas's Cage
- **Hypothesis**: Disabling host occlusion queries (`--gpu.xenos.occlusion_query_enable=false`) eliminates `Begin/EndRenderPass` splits and GPU visibility stalls on MoltenVK; added per-frame counters (`rp`, `oq`, `disp`, `cpbuf`, `cpimg`) and a single-frame `FC3_TRACE` at swap 3118 to pinpoint where M1 GPU spends ~150 ms/frame.
- **Change**: Instrumented `DeferredCommandBuffer::Execute` and `VulkanCommandProcessor::IssueSwap`, ran `-O3` build with `--gpu.vblank_rate=62.0 --gpu.xenos.occlusion_query_enable=false` (`/tmp/fc3-p21.out`, `/tmp/fc3-p21.png`, `/tmp/fc3-p21.sample`).
- **Outcome**:
  - Live 3D Vaas's Cage (`swaps 2990..3126`) unchanged at **`Avg=6.92 FPS (144.41 ms), Med=5.69 FPS (175.69 ms), p95=228.49 ms`**, `vksub=15.56 ms`, `fence=151–166 ms` (`oq=0`), eliminating occlusion queries as the cause.
  - **Root workload revealed** on ~2,150 draws/frame (`true_rt_changes=75`, `msaa_nonzero_draws=64`): every single frame executes **`rp=509–528` render passes**, **`disp=1,306–1,419` compute dispatches**, **`cpbuf=560–586` `vkCmdCopyBuffer`**, and **`cpimg=310–336` `vkCmdCopyBufferToImage` texture uploads** (5–11× higher than Bink's `rp=137, disp=177, cpbuf=52, cpimg=54`).
  - Next: determine why `cpbuf=565` and `cpimg=318` re-run every single frame (checking `clear_memory_page_state`, texture watch invalidation, `direct_host_resolve`, and `native_2x_msaa`) and eliminate the 520 TBDR render-pass flushes / 1,340 compute dispatches.

### Entry P22 — Test `--gpu.xenos.clear_memory_page_state=false` in Live 3D Vaas's Cage
- **Hypothesis**: Disabling frame-end `SetSystemPageFlagsValidWithGPUDataWritten` (`--gpu.xenos.clear_memory_page_state=false`) prevents SharedMemory from clearing CPU page validity every frame, cutting `cpbuf` uploads and `EndRenderPass` splits.
- **Change**: Ran `-O3` build with `--gpu.vblank_rate=62.0 --gpu.xenos.clear_memory_page_state=false` (`FC3_FRAME_TIMES=1`, `/tmp/fc3-p22.out`, `/tmp/fc3-p22.png`, `/tmp/fc3-p22.sample`).
- **Outcome**:
  - Live 3D Vaas's Cage (`swaps 3253..3262`) stayed slow at `137–179 ms/frame` (~`5.6–7.3 FPS`, `fence=92–144 ms`), crisp render. (Note `2990..3262` aggregated `Med=21.35 FPS` only because Bink extended to ~swap 3150 in that run.)
  - `clear_memory_page_state=false` cut per-frame **`cpbuf` from ~565 down to ~200** and **`rp` from ~520 down to ~321**, yet **`cpimg` (~303 texture uploads/frame)** and **`disp` (~1,280 dispatches/frame)** stayed almost identical (`fence=130–144 ms`).
  - Next: instrument why ~303 textures reload every frame (`created` vs CPU watch vs GPU watch) + `rt_disp` vs `tex_disp`, while testing `--gpu.xenos.native_2x_msaa=false`.

### Entry P23 — Test `--gpu.xenos.native_2x_msaa=false` + Trace Why 360+ Textures Reload Every Frame (`txcpu=550`)
- **Hypothesis**: Disabling 2× MSAA tests MSAA tile bandwidth cost, while `txnew`/`txcpu`/`txgpu`/`txev` counters and `FC3_TEX` trace reveal why ~303–364 textures reload every frame.
- **Change**: Added `txnew`/`txcpu`/`txgpu`/`txev`/`rtdisp` counters and `FC3_TEX` dump on `FC3_TRACE`, ran `-O3` build with `--gpu.vblank_rate=62.0 --gpu.xenos.native_2x_msaa=false` (`/tmp/fc3-p23.out`, `/tmp/fc3-p23.png`, `/tmp/fc3-p23.sample`).
- **Outcome**:
  - Live 3D Vaas's Cage (`swaps 3016..3027`) stayed at **`160–193 ms/frame` (~`5.6 FPS`)**, `fence=105–146 ms`, `rp=511–571`, `disp=1,440–1,649` (`rtdisp=127–131`), `cpbuf=552–636`, `cpimg=342–387`, proving 2× MSAA is not the root bottleneck.
  - **Smoking-gun root cause found** in the new counters and `FC3_TEX` trace (393 loads on swap 3027): **`txnew=0, txev=0, txgpu=55`, while `txcpu=527–628` per frame!**
  - Traced to **1 MB invalidation amplification in `SharedMemory::OnPhysicalWrite` (`shared_memory.cpp:509-535`)**: when `!exact_range` (CPU write trap via `HandleAccessViolation`), `OnPhysicalWrite` rounds the write fault out to a **64 host-page block**. Because Apple Silicon M1 has **16 KB host pages** (`page_size_log2_ = 14`), 64 pages = **1 MB (`0x100000`)** — wiping `system_page_flags_valid_` and firing `FireWatchesLocked` for every static DXT texture inside the entire 1 MB window (`0x1A900000..1A9FFFFF`, `0x1C500000..1C5FFFFF`, `0x10700000..107FFFFF`). Static textures (`1C540000`, `1C580000`, `1A9E0000`) re-upload and re-arm `WatchPhysicalWrites` up to **5–6 times within the same single frame** (~393 uploads, ~1,400 compute untile dispatches, ~400 extra TBDR render-pass splits).
  - Next: fix `SharedMemory::OnPhysicalWrite` to invalidate/fire watches ONLY on the exact faulted host page(s) (or non-amplified range) instead of an entire 1 MB (64-page) block, then measure P24.

### Entry P24 — Exact-Page `SharedMemory::OnPhysicalWrite` (Remove 1 MB Block Amplification)
- **Hypothesis**: Removing the 64-page (`1 MB` on 16 KB M1 pages) invalidation expansion in `SharedMemory::OnPhysicalWrite` eliminates false texture invalidations across `0x1A9`, `0x1C5`, `0x107`, cutting `txcpu`, `cpimg`, `disp`, and M1 GPU `fence` wait.
- **Change**: Edited `SharedMemory::OnPhysicalWrite` in `/tmp/fc3-rexglue-upstream/src/gpu/xenos/shared_memory.cpp` to keep exact faulted page bounds instead of rounding to 64-page blocks (`ponytail:` documented), rebuilt `librexgpu-xenos-vulkan.dylib`, ran 148s with `--gpu.vblank_rate=62.0` (`/tmp/fc3-p24.out`, `/tmp/fc3-p24.png` Vaas holding phone, `/tmp/fc3-p24.sample`).
- **Outcome**:
  - Live 3D Vaas's Cage (`swaps 3043..3173`) measured **`Avg=5.95 FPS (168.06 ms), Med=6.18 FPS (161.77 ms), p95=213.27 ms`**, crisp render, zero validation errors, zero device loss (`0` stale protection warnings).
  - Exact-page invalidation slashed **`txcpu` from 527–628 to 99–105 (-82%)**, **`cpimg` from 342–387 to 140–151 (-60%)**, **`disp` from ~1,530 to ~540 (-65%)**, and **`vksub` from ~19.5 ms to ~11.1 ms (-43%)** — yet M1 GPU `fence` time remained at **`~141–163 ms`** (`Med 131 ms` across window, `148 ms` steady state).
  - Remaining per-frame counters: `draws=2,154 med`, `rp=462`, `cpbuf=483`, `rtdisp=139`, `txcpu=102`, `cpimg=145`.
  - Next: test P25 (`--gpu.xenos.clear_memory_page_state=false` + P24 exact-page invalidation) while adding `vkCmdWriteTimestamp` M1 GPU timing on the traced frame to pinpoint which render passes / draws / dispatches consume the ~148 ms GPU time.

### Entry P25 — Combine P24 Exact-Page `OnPhysicalWrite` + `--gpu.xenos.clear_memory_page_state=false`
- **Hypothesis**: Combining P24 exact-page invalidation with `clear_memory_page_state=false` cuts `cpbuf` uploads and `rp` render-pass splits on top of the `txcpu`/`cpimg` reduction.
- **Change**: Ran P24 build (`librexgpu-xenos-vulkan.dylib`) with `--gpu.vblank_rate=62.0 --gpu.xenos.clear_memory_page_state=false` (`/tmp/fc3-p25.out`, `/tmp/fc3-p25.png` Vaas over cage bar, `/tmp/fc3-p25.sample`).
- **Outcome**:
  - Live 3D Vaas's Cage (`swaps 3196..3357`) improved to **`Avg=6.98 FPS (143.19 ms), Med=6.95 FPS (143.92 ms), p95=185.57 ms`**, with `vksub` cut to **`7.36 ms med`** (down from `15.6 ms`), `rp` halved to **`257`**, `cpbuf` cut to **`117`** (down from `565`), `cpimg` to **`136`** (down from `364`), `disp` to **`492`** (down from `1,530`), `txcpu` to **`88`** (down from `550`).
  - Yet **`fence` remains `113–133 ms`** (~125 ms steady state in Vaas's Cage).
  - Next: add `vkCmdWriteTimestamp` hardware M1 GPU profiling on one traced frame (`FC3_TRACE`) to measure exact GPU execution time per render pass, dispatch, copy, and submit.

### Entry P26 — M1 GPU Hardware Timestamps (`vkCmdWriteTimestamp`) & `--gpu.vulkan.dynamic_rendering=false`
- **Hypothesis**: Testing legacy `VkRenderPass`/`VkFramebuffer` (`dynamic_rendering=false`) while collecting hardware M1 GPU timestamps (`vkCmdWriteTimestamp`) across all 3 submits of a live 3D frame isolates the exact GPU operations consuming ~125 ms.
- **Change**: Added `vkCmdWriteTimestamp` / `vkGetQueryPoolResults` instrumentation to `DeferredCommandBuffer::Execute` and `EndSubmission` for `FC3_TRACE`, ran P24 build with `--gpu.vblank_rate=62.0 --gpu.xenos.clear_memory_page_state=false --gpu.vulkan.dynamic_rendering=false` (`/tmp/fc3-p26.out`, `/tmp/fc3-p26.png`, `/tmp/fc3-p26.sample`).
- **Outcome**:
  - `dynamic_rendering=false` matched P25 (`Avg=6.90 FPS / 144.90 ms, Med=6.95 FPS / 143.85 ms`, `vksub=6.99 ms`, `rp=244`), showing dynamic rendering vs `VkRenderPass` is not the bottleneck.
  - **M1 GPU hardware timestamps (`FC3_TS_SUMMARY`, swap 3325)** proved where the GPU time goes:
    - Across the 3 submits (`107.2 + 17.5 + 56.1 = 180.7 ms` total GPU spans): all **compute dispatches** summed to **`20.3 ms`**, **`cpbuf`** to **`5.0 ms`**, **`cpimg`** to **`7.9 ms`**, whereas **Render Passes (`rp_ms`) consumed `80.5 + 7.1 + 28.9 = 116.5 ms`**, led by **`submit=1` depth-only (`ps=0000000000000000, cmask=0000`) shadow/Z passes (`draw_idx=641`, 110 draws = `30.69 ms`; `draw_idx=0`, 482 draws = `15.76 ms`; single draw `#528`, `cnt=672` = `2.23 ms`)** plus `draw #939` (`3.74 ms` single draw).
  - Inspecting translated Metal (`build/diagnostics/cage-lighting-cross.metal`, 13,239 lines for 587 ucode lines) revealed **`SPIRVBuilder::CreateNoContraction*` emits `spv::DecorationNoContraction`**, causing MoltenVK/SPIRV-Cross to wrap **1,096 float ops in `[[clang::optnone]] spvFMul`/`spvFAdd` calls** with zero/inf branches — blocking Apple Metal compiler optimization and inlining across vertex & pixel shaders.
  - Next: remove `spv::DecorationNoContraction` in `SPIRVBuilder` (`spirv_builder.cpp`) for P27 and re-measure live 3D FPS and M1 GPU `FC3_TS_SUMMARY` timestamps.

### Entry P27 — Remove `spv::DecorationNoContraction` (`[[clang::optnone]]`) in `SPIRVBuilder`
- **Hypothesis**: Omitting `spv::DecorationNoContraction` stops SPIRV-Cross/MoltenVK from emitting `[[clang::optnone]] spvFMul`/`spvFAdd` wrappers across all vertex and fragment shaders, enabling Apple M1 Metal compiler inlining and optimization.
- **Change**: Removed `addDecoration(result, spv::DecorationNoContraction)` from `CreateNoContractionUnaryOp` / `CreateNoContractionBinOp` in `spirv_builder.cpp` (`ponytail:` documented), rebuilt `librexgpu-xenos-vulkan.dylib`, ran into live 3D Vaas's Cage with `--gpu.vblank_rate=62.0 --gpu.xenos.clear_memory_page_state=false` (`/tmp/fc3-p27b.out`, `/tmp/fc3-p27b.png`, `/tmp/fc3-p27b.sample`; initial `/tmp/fc3-p27.*` stayed on `PRESS START` due to missed `Return` timing, improving menu `30.75 FPS avg, p95=35.65 ms`).
- **Outcome**:
  - **Bink opening (`1500..2900`)**: locked at **`Avg=30.52 FPS (32.77 ms), Med=30.99 FPS (32.27 ms), p95=35.32 ms, fence=0.0 ms`** (eliminated all 50 ms VSync frame drops).
  - **Live 3D Vaas's Cage (`3510..3672`) jumped ~3.5×**: **`Avg=14.18 FPS (70.50 ms), Med=20.07 FPS (49.82 ms), p95=136.25 ms`**, steady-state tail (`3663..3674`) **`44–50 ms/frame`** (`fence=16.3–33.9 ms`, `vksub=7.7–8.4 ms`, `0` audio underruns during 3D scene).
  - **M1 GPU hardware timestamps (`FC3_TS_SUMMARY`)**:
    - `submit=1` `rp_ms` fell **`80.50 -> 12.04 ms` (-6.7×)** (`draw_idx=641` `30.69 -> 4.37 ms`; `draw_idx=0` `15.76 -> 0.95 ms`).
    - Total `rp_ms` across all 3 submits is now only **`19.63 ms`**, while **`disp_ms` is `24.78 ms`**, `cpimg_ms` `10.24 ms`, `cpbuf_ms` `9.17 ms`, and encoder/submit gaps ~`34 ms` (`total_ms=42.2 + 15.9 + 39.9 ms`).
  - Next: inspect `GPU Commands` (`842/878` active) in `/tmp/fc3-p27b.sample` and shave the remaining ~16 ms (`49.8 ms -> <=33.3 ms`) to lock 30 FPS in live 3D gameplay.

### Entry P28 — Test `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0` on Live 3D Vaas's Cage
- **Hypothesis**: Async MoltenVK queue submits offload `MVKCommandEncoder::encode` (`38%` of `GPU Commands` in `/tmp/fc3-p27b.sample`) to a background queue so `GPU Commands` can advance in parallel.
- **Change**: Ran P27 build with `MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=0 --gpu.vblank_rate=62.0 --gpu.xenos.clear_memory_page_state=false` (`/tmp/fc3-p28.out`, `/tmp/fc3-p28.png`, `/tmp/fc3-p28.sample`).
- **Outcome**:
  - `vksub` dropped **`8.0 ms -> 0.015 ms` (`15 us` med)** and `Bink` stayed locked at **`30.75 FPS avg, 31.01 FPS med`**.
  - However, `fence` wait increased by `+10–15 ms` (`25–41 ms`), leaving Live 3D Vaas's Cage (`3508..3626`) nearly unchanged at **`Avg=13.62 FPS (73.42 ms), Med=19.69 FPS (50.80 ms), p95=160.26 ms`** — proving the ~50 ms frame time is limited by M1 GPU + Metal encoding throughput (`rp=254`, `disp=526`, `cpimg=146`, `cpbuf=114`, `txcpu=96`), not just synchronous CPU submit latency.
  - Next: test `--gpu.vulkan.submit_on_primary_buffer_end=false` (`submits=3 -> 1`) while logging exact `OnPhysicalWrite` / `WatchCallback` addresses on the traced frame to eliminate the remaining `txcpu=96` (`cpimg=145`, `disp=500`, `rp=254`) churn and 34 ms encoder-switch gaps.

### M1 frame pacing tests, December 8 morning

- Recomputed the P28 cage measurement from the present timestamps. Frames 3509–3626 averaged 13.62 FPS, with a 3.90 FPS 1% low. Here 1% low is the reciprocal of the mean of the slowest 1% of frame intervals.
- On the P29 diagnostic backend with a single submission per primary buffer sequence, the textured cage was visible. Frames 3521–3770 averaged 17.59 FPS with a 5.59 FPS 1% low. The checkpoint advances between samples, so this is not a deterministic replay.
- Tested a separate copy of the three archives containing DefaultRenderConfig.xml. Setting Xenon resolution to 832×480 still produced 1280×720 at swap 3623. Retail archives were not edited. Found three fixed 1280×720 pairs in sub_8332C600 after XGetVideoMode, including device setup and viewport. Testing a separately linked 768×432 build.
- The P29 trace records repeated CPU watch invalidations on compressed DXT pages within one frame. A candidate uses exact comparisons against previously staged page bytes and GPU write revisions to avoid redecoding unchanged compressed textures. Device uploads and write watches are preserved. The candidate is under measurement.
