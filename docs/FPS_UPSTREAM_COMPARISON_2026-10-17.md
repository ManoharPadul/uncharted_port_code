# FPS comparison: upstream versus Main

Fetched Supermedo/main on 2026-10-17: `68c8cf9a6563d653ed17ce72d758aaa5f33a7a76`.
Reference implementation:
https://github.com/Supermedo/uncharted_pc/blob/68c8cf9a6563d653ed17ce72d758aaa5f33a7a76/gpu/shadps4/video_core/renderer_vulkan/vk_shader_hle.cpp

## Verified code differences, not measured FPS attribution

The added material-copy candidate intercepted every eligible `2d215c3b` copy
(up to 4 KiB), including copies with CPU-owned source and destination. It used
`WriteMaterialConstant`: two SyncRecording/WaitHostCopies pairs, resident-arena
checks, synchronization and a staging-buffer GPU copy. GPU-written sources may
add a synchronous exact download. Upstream keeps CPU-owned copies in guest
memory and uploads the destination on demand. The current user log confirms the
added ordered path ran, but has no frame-stat breakdown to quantify its share
of the reported FPS gap.

Changes made:

- When BOTH ranges are CPU-owned according to the existing page tracker, use a
  bounded snapshot, write guest backing, and invalidate the destination for the
  ordinary deferred upload. Do not call WriteMaterialConstant in this case.
- Keep the ordered publication/readback path whenever either range is GPU-owned;
  do not discard GPU neighbours, shadow data, or synchronization to gain FPS.
- Replace per-copy vector allocation with bounded uninitialized stack storage;
  only successfully read bytes are published. Keep overlap-safe snapshots.
- Stop the new material log's atomic increment once its eight-message limit is
  reached. Existing upstream scalar-copy logging is unchanged.
- Add opt-in material-path counts and wall time to BB_FRAME_STATS output.
  No material clocks/counter increments run when that diagnostic is disabled.

The optimization may help little if nearly all material destinations are marked
GPU-owned. That is why the next same-scene capture is required; do not claim an
FPS improvement or stable 60 FPS based on source inspection or these tests.

## Other retained costs

- U3 exposure tracking can require a real GPU-to-CPU result readback. It is
  distinct from the cheap gamma-setting atomic load, and remains enabled for
  brightness correctness until measurements justify a safe replacement.
- Save/movie cleanup has explicit GPU completion fences at boundaries; it is not
  a steady-state per-draw operation, but can cause transition pauses and uploads.
- Resource mapping checks and queued texture invalidations add CPU work, but
  protect against crashes/corruption. They were not removed speculatively.
- Global DMA, draw parallelism, DOF settings and cleanup defaults are unchanged.
  The preceding U3 material-emitter correction remains installed.
- Both this Windows build and upstream's Windows build default to LTO OFF;
  this comparison does not establish an optimization-build-mode discrepancy.
- A shader-cache version bump preceded this work; first-run compilation must be
  excluded from a warmed same-scene comparison.

## Verification / comparison

Build and material-copy, material-SRT-emitter, texture-coherency,
transition-cleanup, pipeline-ownership and resource-validation tests passed.
Both synthetic material SPIR-V modules pass Vulkan 1.3 validation. These are not
gameplay/FPS or visual gun-texture tests.

Package includes `Test-Material-Copy-FPS.cmd`:

1. Default invocation: optimized CPU-owned copies, BB_FRAME_STATS enabled.
2. Invoke with `ordered` argument: previous ordered material path, same other
   fixes and settings. The stack-allocation improvement remains in both runs.
3. Use the same game, save, camera, resolution, upscaler/frame-generation options,
   frame limit and warmed cache, with one game runtime at a time.
4. Keep each run's actual configured last_run.log before restarting. Compare the
   Material copies wall ms/frame, frame intervals, scheduler waits, readbacks,
   CPU work and displayed FPS. Material wall time includes blocking waits and
   is not an additive independent GPU timing or a general CPU-utilization figure.

`UNCHARTED_MATERIAL_DEFER_UPLOAD=0` reverts only the new deferred-publication
choice. It does not disable the material coherency candidate or other fixes.
## First logged run after optimization

The actual configured runtime log identifies **U1**, `eboot.bin`, CUSA02320 1.02,
not U2/U3. Preserved snapshot:
`dist/uncharted-windows/user/fps-u1-before-resource-timing-20261017.log`.
Heavy-scene windows report roughly 24-27 FPS / 2160 draws per frame, no steady
shader compilations, stage A draw-pipe wait about 44%, stage B busy about 89%.
Material copies are about 25-27 deferred copies/frame, zero ordered copies, and
0.128-0.138 ms/frame. This rules out the ordered material-copy path as the main
cause of THAT run's slowdown; it does not establish the cause in U2/U3.

Texture-helper serial binds are expected with the upstream default (helper is
opt-in), so that line alone is not a regression. GPU-thread timing reported as
0.00 us/draw on Windows is not a trustworthy total CPU cost measurement. Neither
the pipeline-busy percentages nor absent GPU tick waits establish GPU hardware
utilization.

Added opt-in BB_FRAME_STATS resource counters for buffer binds, texture binds
and mapping checks. Mapping-check time is included in the other costs and must
not be added again. Timers can perturb diagnostic timing; disable BB_FRAME_STATS
for final player-facing FPS measurements. No mapping guards or parallelism
defaults were removed/changed based on these partial observations.

Current U1 resource-timing run is preserved at
`dist/uncharted-windows/user/fps-u1-resource-timing-20261017.log`. It reports
24-25 FPS, about 2340 draws/frame, material copies 0.12-0.13 ms/frame,
buffer binds about 0.57 ms/frame, texture binds about 1.0 ms/frame and mapping
checks about 3.4-3.7 ms/frame / 12,700 calls per frame. Mapping checks also occur
outside the timed binding functions, so their total is NOT wholly included in
binding time. The diagnostic label has been corrected to 'overlaps other timings'.

`DispatchDirect:1846` accounts for roughly 40% stage-A waiting. Source comparison
shows this HLE ordering drain is identical in upstream. It identifies a wait
site, not proof a new fix caused it, and its time overlaps stage-B work. No
unsafe drain removal or performance gain is claimed. Shader compilation is
zero in these windows. The running U1 process was left untouched at user request.
