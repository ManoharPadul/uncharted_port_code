# Reference material synchronization audit

Checked live bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port main:
2ed0d8f150f7799b1ce10444cdb7af35b53ce6de, unchanged from the previous audit.
Local reference: F:\Uncharted_Combined_Sources_20261017\bc160201983.

Source evidence under gow3_pc:

- gpu/shadps4/video_core/buffer_cache/buffer_cache.cpp, WriteThrough:
  publishes bounded constant copies to guest backing and an ordered GPU staging
  copy; updates exact GPU-owned byte ranges and protects pending readbacks from
  restoring older data over rewritten destinations.
- gpu/shadps4/shader_recompiler/info.h, RefreshFlatBuf: invokes a pre-walk hook
  before CPU pointer/table reads, and a post-walk hook afterward.
- gpu/shadps4/video_core/renderer_vulkan/vk_rasterizer.cpp, SrtPlanFor and
  SyncSrtTables: decodes/caches walker table dependencies, resolves root/nested
  pointers and downloads table extents actually written by the GPU before the
  CPU reads them. Its ordered owner/shared-range machinery is important.
- gpu/shadps4/video_core/renderer_vulkan/vk_shader_hle.cpp: coherent scalar-copy
  handling and GPU-result paths are coordinated with that table synchronization.

This is an ownership/visibility mechanism. A shader colour substitution or just
clearing image caches does not implement it. Native's bounded material helper
and transition refresh are only partial adaptations.

The reference's analysis/STATUS.md documents concrete zero-versus-populated
lighting/material constants and sampled pistol atlases. It does not prove the
same resource fails in this user's black-gun scene. Its README still reports
CPU-limited heavy U2 scenes and open U3 shirt flicker.

A targeted native pre-walk synchronization candidate is implemented behind
UNCHARTED_SRT_SYNC=1, U2/U3 only, default off. Test-SRT-Material-Sync.cmd enables
it; passing `off` runs the same runtime without it. Static generated walkers are
decoded once into actual read dependencies, including nested pointer reads.
Dynamic/unknown walkers retain the existing native behavior rather than guessing
table sizes. Pending writers are checked before the shared ownership query;
only dirty/pending exact reads drain and download. Mutation locks are enabled
only for the candidate, never held across drains or GPU waits. Speculative
workers do not enter this owner-thread synchronization path.

Source review corrected two candidate issues before installation: only actual
read spans must be mapped, not unused gaps; a failed required sync stops with a
shader-hash diagnostic instead of drawing with fabricated zero constants.
Focused tests cover generated walkers, nested GPU-written pointers, static
windows, sparse mappings, dynamic rejection, failure and pending/completed races.

The scalar material path also finishes earlier host-copy snapshots before a
deferred CPU rewrite. Out-of-source formatted reads fall back to the actual GPU
shader so the destination tail is zeroed instead of retaining old words.

Default worker backoff and the CPU lookup reductions are installed separately.
No claim of a verified gun fix or reference-equivalent renderer is justified
until the candidate passes source/build checks and affected-scene comparison.

Subsequent user test exposed a native optional-table compatibility issue in the
candidate. See U3_SRT_CRASH_AND_TEXTURE_BASELINE_2026-10-18.md for the corrected
recovery behavior, unaligned-table handling and mip-baseline validity repair.
Its runtime supersedes the preceding candidate; live gun restoration remains
unverified.
