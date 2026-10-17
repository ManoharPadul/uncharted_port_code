# Black guns, blue-texture interaction and remaining fixes

Main: `F:\Uncharted_Native`. This updates the earlier audits; it is not a claim
that all games, versions or bugs have been solved. No pub group is restored.

## What the chat tests establish

- User confirms the corrected U2/U3 DOF mask removal works. Retain its barrier
  flush and queued-draw register snapshot; neither is pub code.
- User reports guns looked correct before blue-texture corrections, then became
  black while blue textures improved. This is a strong regression lead, but not
  a component-isolated capture or proof of a particular shader failure.
- User still reports black guns after material-copy synchronization, CPU-owned
  transition refresh and the EXEC-aware lane correction. Do not call any of
  those a verified black-gun cure.
- Separate New folder (2): all three suspect groups removed -> FPS high across
  games; pub-only Test A -> FPS dropped. This implicates that **group**, not one
  proven function. Brightness-only and movie-refresh-only tests were not completed.
- Main differs from that test: it never had its 64-byte merge helper. Main's
  pub-specific guards were removed at the user's request. Do not attribute all
  main FPS loss to a helper absent from main.

## Your shadPS4 build: what actually differs

The named worktree `E:\shadps4\_worktrees\uncharted-pr5047-integration-20260920`
contains unresolved renderer/cache merges. The audit reads committed objects,
including `204054e9c` and `e4e388051`; it does not copy conflict-marked source.

At `e4e388051`:

- `src/video_core/renderer_vulkan/vk_rasterizer.cpp:16080-16102` serializes
  U2/U3 buffer/image write-fault handling together. Before a genuine CPU write,
  it preserves tracked image data; its comment explicitly identifies streamed
  weapon/vehicle aliases and zero-filled textures. It avoids old-image readback
  when the caller has already written authoritative CPU data (`download=false`).
- Main `Rasterizer::InvalidateMemory` instead invalidates the buffer and then
  image cache, with a different asynchronous shadow protocol. Main's image
  readback tracking currently targets selected exposure results, not every
  streamed weapon alias. Merely inserting `texture_cache.ReadMemory` would not
  reproduce shadPS4's full tracking/preservation behavior.
- Save/movie handoffs in the old build retire discrete guest buffer identities.
  The later policy preserves GPU-owned data and retires CPU-authoritative state.
  Main uses persistent sparse arenas: its CPU-range refresh is an adaptation,
  not identical buffer retirement. Blindly retiring whole arenas or reading all
  GPU data into a newly loaded save risks regressions and stalls.
- `src/video_core/buffer_cache/buffer_cache.cpp:4596` also documents retention
  pressure evicting static/material buffers and producing black weapons. Those
  discrete-buffer allocation thresholds are not directly transferable to main's
  sparse arenas.

No matching, proven gun-colour fragment-shader replacement was found. U3's
`c6ee45bb` DMA exception is a material-path lead, not a verified gun identity;
it remains excluded with the removed pub group.

## Reference repository: actual correction, not a gun-fix claim

Live ref check still reports `2ed0d8f150f7799b1ce10444cdb7af35b53ce6de`.

[Reference STATUS](https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/blob/2ed0d8f150f7799b1ce10444cdb7af35b53ce6de/analysis/STATUS.md)
describes stale GPU-written per-object/lighting constants seen as zeros by its
CPU resource-table walker. Its original correction returned small writes at
submission. Current code combines coherent `WriteThrough` for CPU-sourced copies
with `SyncSrtTables` before reading GPU-written tables. This documents dark world/
character materials, not a proven reproduction of this user's black guns.

Reference source under `gow3_pc`:

- `gpu/shadps4/video_core/buffer_cache/buffer_cache.cpp:822`: `WriteThrough`.
- `gpu/shadps4/video_core/renderer_vulkan/vk_rasterizer.cpp:2473`: `SyncSrtTables`;
  enabled by default unless `GOW3_SRT_SYNC=0`.
- `gpu/shadps4/shader_recompiler/info.h:252`: pre-walk synchronization hook.
- `vk_shader_hle.cpp`: refuse CPU HLE for swizzled/thread-indexed/non-dword,
  multidimensional or incompatible workgroup descriptors. Main's general scalar
  HLE still lacks the complete equivalent eligibility checks.

Main's bounded <=4 KiB material-copy candidate is not this full consumer-side
table synchronization system. A nonzero captured constant block also does not
prove every material pointer/texel is current.

## Concrete blue-texture/material interaction corrected in this batch

Two code paths failed to notify sampled texture aliases about newer buffer data:

1. `TextureCache::InvalidateMemoryFromGPU` accepted only writes with exactly the
   image's base address. Interior mip/partial writes and images contained in a
   larger written range were skipped.
2. Successful scalar-copy HLE skipped the normal storage-buffer binding path,
   which supplies that image-alias invalidation for real GPU dispatches. The
   material helper and generic CPU scalar-copy completion updated backing/buffer
   state but did not perform the corresponding image notification.

Blue-texture per-mip baselines preserve a GPU-owned image if its CPU bytes have
not changed. A GPU-buffer update does not change that hash. Without the dirty
notification, an old image can be retained even though its backing buffer is
newer. Earlier missing baselines could accidentally force another upload and
mask this coherency gap. This explains a mechanism consistent with the report;
the actual gun resources still require visual confirmation.

Correction:

- Use precise nonempty byte-range overlap, including contained/interior aliases;
  do not invalidate unrelated textures merely sharing a tracking page.
- After successful HLE publication, issue the same alias notification as a real
  storage-buffer dispatch. Failed copies and GPU fallbacks keep their old path.
- `GpuDirty` makes refresh use the current buffer even when CPU mip hashes match.
  Keep the blue-texture hashing, GPU-ownership and eviction protections intact.
- No broad cache reset, shader colour override, new CPU/GPU idle wait or readback.
  This adds alias lookup on successful scalar HLE copies, so zero FPS impact is
  not claimed without same-scene measurements. First eight alias hits are logged.
- No shader binary/cache-version change: this batch changes resource coherence,
  not generated shader code. U3 stays `2026101803`, other titles `12`.

## Current inventory

| State | Fix groups |
|---|---|
| Present | Supermedo baseline/FrameBegin wait/Intel compatibility; expanded EOP matcher; treasure/descriptor/format guards; SRT fault/offset recovery; specialization ownership; partial DMA/deferred-signal ordering; sampler lifetime/fallbacks; legacy RSQ; EXEC-aware read-first-lane; shared blue-texture coherency; bounded material-copy helper; ownership-preserving save/movie handoffs and staging cleanup; CPU region lookup cache; MP3 decode; provenance/crash diagnostics; custom UI, centered save/load/overwrite, pic0 artwork and remembered-slot mechanisms. |
| Confirmed by user | Current resolution-independent U2/U3 DOF removal. No new visual gun-fix confirmation yet. |
| Deliberately removed | Pub `7fdd6f1e` special compile/output/permutation and reserved-descriptor cases; `c6ee45bb` forced material DMA; separate build's 64-byte merge helper. Generic safety is retained. No removed pacing, cloth clamps or blanket sync experiments re-added. |
| Still missing/partial | Reference pre-walk GPU table synchronization and general WriteThrough; protected U1 ray/U2 copy64 EOP result queues; GPU-only U2 copy64 coupled to those queues; recorder/flip/readback ordering; hot-window/readback pruning; backing-copy lock-avoidance; full scalar-HLE layout eligibility; full guest-resolution/movie-address rewrite. |
| Not imported automatically | 512 MiB stream-buffer enlargement; byte-merge removal; opt-in wave/barrier experiments; PS5 libraries. They are not established gun or FPS fixes. |
| Still unproven/unresolved | Black guns; all floating/clipping/NPC cases; Sully cloth; all cinematic Skip/death/streaming assertions and shader-name lookup halts; stable 60/120 FPS. DLSS bridge remains absent. |

Brightness/exposure stays installed: several host replacements and target
tracking apply to **U2 and U3**, not exclusively U3. Decoder reset/delete handoff
remains opt-in; ordinary save and recognized movie-arena hooks are active in the
latest U2 log. The log shows 34/89/101 MiB CPU-owned transition refreshes and
successful material copies while the user still reports black guns. Presence
of those calls is not proof of correct texture content.

## Tests and next comparison

- Texture coherency tests: base/interior/contained/adjacent/same-page/empty/high-
  address ranges; unchanged CPU hashes must not suppress a GPU-dirty upload.
- Source integration contracts: both successful HLE paths notify aliases, and
  overlap invalidation sets GpuDirty instead of base-only matching.
- Preserve DOF regression checks, resource/pipeline/SRT/material checks.
- These are CPU/policy/code checks, not actual gun-image or FPS measurements.
- Test main with the same U2/U3 save, gun aimed, then save/cinematic return and
  death/reload. Check blue textures and warmed FPS together. Keep the new log.
  Do not stack more unrelated fixes before this regression check.

Backup: `F:\Uncharted_Native_backups\before-gun-alias-fix-20261018`.
No game files, saves, settings, or the separate New folder (2) were changed.
