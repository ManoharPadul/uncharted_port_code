# Main-build fix audit and intermittent DOF correction

Latest reconciliation (including the user's blue-texture/black-gun regression
report and targeted alias invalidation correction):
`FINAL_GUN_AND_MISSING_FIX_AUDIT_2026-10-18.md`.

Follow-up: user confirmed the DOF fix working. EXEC-aware lane selection and
the centered save layout are now implemented in the subsequent test batch;
see `REFERENCE_BATCH_EXEC_SAVE_2026-10-18.md`. That supersedes the EXEC-missing
row and cache version in this initial audit, not the other outstanding items.

Target: `F:\Uncharted_Native`, including the dirty working tree at HEAD `1716f4d`.
This supersedes the older audit's statements that pub guards remain installed.
No missing reference bundles were imported during this audit.

## Verified reference revisions

Live `git ls-remote` checks on 18 October 2026 returned:

- [Supermedo](https://github.com/Supermedo/uncharted_pc/commit/68c8cf9a6563d653ed17ce72d758aaa5f33a7a76): `68c8cf9`, unchanged.
- [bc160201983](https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/commit/2ed0d8f150f7799b1ce10444cdb7af35b53ce6de): `2ed0d8f`, unchanged. Implementation is under `gow3_pc`; fix bundle `bd3a22f`.

This is a fix-group/code audit, not proof of equivalent GPU behavior or an exhaustive
verification of every title, patch version, scene and executable.

## Present in main

Paths below are relative to this repository; `G` means `gpu/shadps4`.

| Group | Implementation / scope |
|---|---|
| Frame-reuse assertion wait | `src/probe.c`, `patch_eop_tick_check`: retains Supermedo FrameBegin wait and broader exact-string/SIB matcher. Does not bypass unrelated mesh assertions. |
| Intel compatibility | `G/video_core/renderer_vulkan/vk_instance.cpp`: dynamic vertex-input compatibility. |
| Treasure effect protection | `G/video_core/amdgpu/resource_validation.h`, rasterizer pending writes and buffer binds: size overflow, alignment, stride and 64 MiB checks for `8f067540`/`7d7e7206`. |
| Texture/format safety | Same validation header, texture binding and `pixel_format.h`: mapped footprint, reserved layout and unsupported-format handling. Generic guards retained, not pub-specific descriptor substitutions. |
| SRT faults and offsets | `G/shader_recompiler/ir/passes/flatten_extended_userdata_pass.cpp`, `srt_codegen.h`, signal context: shift correction, child-stack recovery and retry protections. |
| Reload shader-permutation ownership | `vk_pipeline_cache.h`, `specialization.h`: cache-owned specialization pointers, resource-list lengths. Not a guarantee against every death/reload crash. |
| DMA/deferred-signal order | `G/video_core/amdgpu/liverpool.cpp`, `vk_scheduler.h`: guest-memory DMA waits for prior host copies/signals; atomic counters retained. Only part of the reference's larger result-publication system. |
| Samplers | `texture_cache.cpp`, `liverpool_to_vk.cpp`: deferred destruction and defined reserved-enum fallbacks. |
| Legacy RSQ | `vector_alu.cpp`: dedicated legacy zero/finite handling, ordinary RSQ unchanged. |
| Blue/stale texture coherency | `gpu/shim/bbgpu.cpp`, texture cache and `coherency_policy.h`: queued backing invalidation, GPU ownership protection, per-mip hashes, separate mip/layer containment and stencil association. |
| Material-copy candidate | `vk_shader_hle.cpp`, `material_copy_policy.h`: bounded CPU-owned deferred upload, ordered fallback for GPU-owned ranges. Black guns are still user-reported; this is not a confirmed universal gun fix. |
| Save/movie handoffs | Existing-slot mount in `src/runtime_savedata.c`, decoder hooks, rasterizer `PrepareGuestStateHandoff`: preserve GPU-owned state and refresh CPU-owned U2/U3 buffers. Decoder reset/delete handoff is opt-in. Not an event hook after every death. |
| Transition cleanup | Rasterizer cleanup policy and staging-pool trim: bounded boundary cleanup, not arbitrary full cache deletion. |
| Exposure / brightness | `vk_pipeline_cache.cpp` host replacements, render-target read tracking, presenter gamma. Some exposure replacements apply to **U2 and U3**, prefix replacement only U3. Visual correctness and cost remain unconfirmed. |
| DOF removal | Rasterizer `ShouldDisableUnchartedDofMaskPass` / `ClearUnchartedDofMask`: known U2/U3 shader/attachment signature, not dimensions. Correction below. |
| CPU region lookup | `src/runtime_memory.c`: generation-checked, 64-set/two-way region cache. Not the reference's full lock-avoiding backing cache. |
| MP3/audio and diagnostics | `src/runtime_ajm.c`: FFmpeg MP3; `probe.c`/`run.py`: executable/version/hash provenance and intentional guest halt diagnostics. AAC not added. |
| Custom launcher/save UI | `launcher/uncharted_launcher.py`, `src/runtime_services.c`, `runtime_savedata.c`: branding, save/load/overwrite and remembered slot mechanisms. Presence is not proof every reported auto-continue persistence issue resolved. |

Shared texture/generic safety paths cover U1/U2/U3. Title-specific selectors in
`G/common/uncharted_title.h` recognize Collection CUSA02320/02343/02344 and
standalone CUSA03280/03281/03282. This does not verify every regional binary.

## Absent, partial, or intentionally excluded

| Reference group | Main status |
|---|---|
| U3 pub-specific group | **Excluded as requested.** No `7fdd6f1e` required-output/permutation or reserved-nibble substitutions, no `c6ee45bb` forced material-DMA exception. No 64-byte shadow-merge pub helper. Ordinary bytewise merge remains. |
| U2 copy64 GPU-only floating fix | **Missing.** Main still allows CPU HLE for `6a6422a9`; reference defaults to GPU execution and couples it with result publication. Do not change this single switch in isolation. |
| U1 ray/U2 copy64 protected EOP result publication | **Missing.** Reference downloads selected protected result ranges before publishing fences. Main lacks the coordinated queue/locking/alias machinery. |
| Multithreaded flip ordering | **Missing reference implementation.** Reference places flips behind recorder/readback completion. Existing threaded recorder alone is not this fix. |
| Readback reduction/hot-window/page pruning | **Missing reference machinery** (`cpu_write_hot`, `page_writes`, selected result ranges). Claimed 74–85% reduction is not measured here. |
| Backing-copy CPU fast path | **Partial.** Main's region cache exists, but backing reads/writes still acquire locks; reference uses additional cached fast paths. |
| Stream-buffer capacity | Main 128 MiB versus reference default 512 MiB. Not automatically expanded, especially for lower-memory PCs. |
| Reference aiming-focus restoration | **Absent intentionally:** main disables DOF instead. Reference corrects PS `9f801363` crosshair constants from 1920×1080 HUD space to render space; requires valid GPU focus-result publication too. It is not a blur-removal replacement. |
| Reference native guest-resolution feature | **Not fully imported.** Main primarily scales/proxies guest targets; reference changes guest dimensions, addresses, pitches, movies and constants together. |
| EXEC-aware read-first-lane | **Missing.** Requires coordinated IR/backend/SRT changes. Extra reference barriers remain opt-in and explicitly did not solve character flicker. |
| Byte-merge removal | **Not imported.** Main still defaults `BB_GPU_MERGE` on; preserve known ownership rather than turning it off speculatively. |
| Pacing/cloth/PS5 experiments | Not re-added. No verified fix for Sully cloth/hair, all floating/clipping cases or guaranteed stable 60/120 FPS. |
| DLSS package bridge | `uncharted_dlss.dll` and NVIDIA runtimes absent from this package. Backend source exists, but DLSS cannot be visually validated/advertised as working without a compatible bridge. |

Earlier user logs still include unresolved shader-name lookup halts, streaming
submesh assertions and version-dependent guest faults; see `USER_LOG_FIXES_2026-10-17.md`.
The reference's crash-free/FPS claims do not establish those outcomes here.

## Intermittent blur: concrete correction

`BeginRendering(pipeline)` queues attachment layout/access barriers via
`Runtime::Transit`. Normal DrawRecord flushes these before beginning rendering;
the DOF shortcut did not. It began a load-op clear while barriers remained queued,
then later draws could sample the mask. This is invalid synchronization regardless
of resolution; target/proxy changes can expose it. It is a plausible cause of the
reported intermittent blur, **not yet a visually confirmed sole cause**.

The shortcut now ends an existing render pass, flushes pending barriers, starts
and ends the zero-mask clear, and invalidates the render-state memo. Both direct
and indirect draw recording use it. No CPU/GPU idle wait, per-frame readback,
focus restoration, cache wipe, or pub code added. Shader binaries did not change,
so no shader-cache version bump is necessary for this correction.

This acts on the mask before later post-processing and therefore is independent
of FSR1 spatial presentation, FSR3/4 temporal reconstruction and DLSS selection.
It does not remove intentional temporal-AA softness, low internal-resolution
detail loss, motion blur, pre-blurred assets or prerecorded-movie blur. Existing
DOF shader signature is retained; unknown variants need a capture, not blanket
shader skipping. Eight bounded log messages identify actual clear dimensions/PS.

## Validation and remaining test

- Runtime builds; `git diff --check` passes.
- Three CPU-only source contracts verify ordered barrier/clear calls, both draw
  entry points and resolution/provider-independent matching. These are structural
  regression tests, not GPU image comparisons.
- Resource-validation, pipeline-ownership, texture-coherency, UI-composition and
  upscaler-support tests pass. Upscaler-support's test-only Windows environment/
  temporary-path compatibility was corrected; production settings untouched.
- Existing `scene-resolution-test.exe` crashes during Vulkan initialization on
  this Windows run, before target-eligibility output; **not a passing GPU test**.
- User test still required: same save/camera at 1080p, 1440p, 4K, aiming on/off,
  save/chapter return; repeat available FSR presets. Check first eight `Uncharted
  DOF mask cleared` lines. Compare warmed FPS, not first-use shader compilation.
- DLSS visual test remains unavailable in the current package.

Pre-change rasterizer and installed runtime backup:
`F:\Uncharted_Native_backups\before-dof-barrier-fix-20261018`.
Saves, configs, other fixes and `F:\New folder (2)` are not changed.

## Follow-up: intermittent clearing with the threaded recorder

The subsequent U2 CUSA02320 log contains successful `1920x1080` mask-clear
messages, but the user still reports intermittent blur. Code inspection found
the detector used `liverpool.regs`, the scanner's live registers, while recording
uses `stage_regs`, restored from the queued draw packet. These can describe
different passes: primitive/index-count checks can reject the correct shader
using a later draw's state. This is independent of render dimensions.

Both direct and indirect detector calls now pass `Regs()`, the same snapshot
used by `PrepareRenderState` and the rest of recording. No resolution/provider
filter was added: all target dimensions remain eligible for the known U2/U3
mask shader/attachment signature. Four source-contract tests pass, including a
regression preventing the detector from reading scanner registers. Visual/FPS
confirmation is still pending; the log messages alone do not prove every pass
was intercepted. Pub handling remains excluded. U1 is unchanged.
