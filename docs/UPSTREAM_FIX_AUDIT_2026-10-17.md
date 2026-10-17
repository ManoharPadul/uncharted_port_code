# Upstream comparison and compatible ports

Compared the live upstream refs on 17 October 2026:

- https://github.com/Supermedo/uncharted_pc/commit/68c8cf9 — unchanged from this
  project's upstream baseline; no new commits to merge.
- https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/commit/2ed0d8f
  — implementation under `gow3_pc`, latest fix bundle `bd3a22f` (0.1.2), plus
  earlier `d21b6da` and `b9e64a4`.

The local working tree was preserved before importing compatible changes at
`F:\Uncharted_Native_backups\before-repo-fixes-20261017`.

## Added to this main source

| Missing change | Adaptation |
| --- | --- |
| Treasure-effect buffer guards | Reject oversized/truncated bindings before allocation; hashes `8f067540` and `7d7e7206` also reject misalignment, huge strides and sizes over 64 MiB. Widen size multiplication to avoid overflow. Apply in binding and early pending-write collection. |
| Texture descriptor guards | Reject reserved swizzles/tile modes and inverted mip ranges before decoding; validate the complete mapped footprint in normal/helper paths, not merely the first address. |
| Formatted-buffer assertion guards | Unsupported lowered format pairs produce null loads/no stores instead of entering packing assertions. Preserve the existing U3 pub-specific guard. |
| DMA/EOP ordering | Guest-visible DMA fills/copies wait for earlier host copies and deferred signals using existing APIs, like WRITE_DATA already does. No new global GPU-finish operation. |
| Sampler GPU lifetime | Keep an evicted sampler alive through the scheduler's deferred-release tick; preserve GC thresholds. |
| Reserved sampler values | Use the reference's defined fallback values rather than asserting; valid enum behavior unchanged. Do not import arbitrary texture-format substitutions. |
| Dedicated legacy RSQ instruction | Import the reference's zero selection/finite clamp for this opcode only. Keep existing ordinary RSQ and MAC/MAD behavior. The reference gated this under a wider experimental switch; GPU numerical/gameplay behavior needs testing here. |

Shader binary version changes from 9 to 10; metadata version remains 8 from the
U1 SRT crash fix. Old cache files are not deleted. Compilation may occur again.

## Already present or intentionally preserved

- Supermedo's 0.3.2 FrameBegin wait and 0.3.3 Intel compatibility baseline.
- The existing LDS synchronization/divergent-loop protections and atomic deferred
  signal counters; those are not missing reference fixes.
- Current shader-permutation ownership and resource-list length checks.
- Custom U3 brightness/exposure and pub guards, U2/U3 DOF mask clearing,
  save/cinematic buffer handoffs, new SRT fault recovery/offset corrections.
- Launcher branding/version 0.0.1, save/load/overwrite UI, saves and settings.

## Not imported as standalone fixes

| Reference change | Reason / remaining work |
| --- | --- |
| U2 copy64 GPU-only execution | Requires coherent guest-visible result handoff and GPU-written SRT-table reads. Changing HLE alone can replace premature copies with stale results. No claim that floating/clipping is solved. |
| U1 ray results and precise EOP readback | Coupled to protected readback publication, fence lifetime, memory aliases and result queues. Requires a coordinated integration and death/reload testing. |
| 74–85% readback reduction / async defaults | Depends on the reference's hot-window/readback machinery, not a removable wait or one-line optimization. Performance numbers are reference claims, not measurements of this build. |
| Multithreaded flip/fence bundle | Needs recorder-task/fence ownership changes, not the old independent-vblank scheduler. Keep the user's removed pacing experiments removed. |
| Per-page write-list pruning | Reference-only `page_writes` infrastructure is absent here. Do not cap `gpu_modified_ranges`, which holds authoritative dirty state. |
| 512 MiB stream-buffer expansion | Not automatically allocate another 384 MiB without scene/memory-pressure evidence, particularly for lower-memory systems. |
| EXEC-aware read-first-lane | Requires coordinated IR/backend/capability/SRT handling and wave32/64 tests. Not a safe single-function replacement. |
| Extra wave64 ballots and buffer barriers | Explicitly opt-in experiments in the reference; its comments say they did not fix U3 flicker. Not enabled or advertised as cloth fixes. |
| Guest-resolution/movie scaling | Main currently presents/scales the 1080p guest image; reference changes guest render dimensions, decoder output, pitches, addresses, shader literals and cache keys together. Separate feature. |
| Aiming-focus restoration | Keep the requested DOF removal instead of replacing it with reference DOF/focus logic. |
| Updater/other branding/profiling/cheats | Not graphics fixes; retain the user's custom launcher and no upstream update prompts. |

The reference still lists Sully cloth flicker as unresolved. Neither its release
notes nor this comparison prove those symptoms fixed on this build.

## Verification scope

`resource-validation-test`: boundary/overflow/mapping/format/layout predicates.
`pipeline-ownership-test`: cache ownership plus valid/reserved sampler mappings.
`srt-crash-test`: previous real fault/retry regression.
`rsq-legacy-ir-test`: actual translator dispatch and emitted graph for both signed
zeros and 1/4, with ordinary RSQ unchanged; not GPU numerical execution.

Gameplay, FPS, death/reload, texture colours and cloth need user retesting. Do not
label the entire reference engine merged or all reported bugs fixed.
