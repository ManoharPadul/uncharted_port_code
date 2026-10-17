# Last-pass audit: what the FPS/pub removals actually removed

Subsequent implementation: `MATERIAL_DMA_AND_SCALAR_GUARDS_2026-10-18.md`
records the user's requested restoration of the separate U3 material exception
and scalar-copy guards. The pub/skinning bundle remains excluded; the larger
missing systems below are still outstanding. This document preserves the audit
of what was removed, not a claim that the material exception is still absent.

Target: `F:\Uncharted_Native`. Audit only: no renderer, shader, settings, cache,
save or executable changes made during this reconciliation.

Evidence: the user's test reports in this chat, current source, the five exact
pre-removal source copies under
`F:\Uncharted_Native_backups\before-remove-pub-fps-test-20261018`, and the separate
build's saved baseline/Test A notes. Historical notes are not assumed current.

## Important conclusion

**Do not restore the whole old bundle.** Most generic protection was not removed
from main. One distinct U3 material-read exception was bundled with the pub
removal and is worth a separate test. Its necessity and FPS cost remain unknown.
Several larger reference fixes were never fully imported; they are new porting
work, not collateral damage from the pub rollback.

## Test history, without conflating the builds

1. New folder (2), blue-texture fixes on, three suspect groups off: user reports
   high FPS in all games.
2. Groups were pub merge/scoped guards; brightness/exposure; decoder-end refresh.
3. Pub-only Test A restored several things together, including the 64-byte merge,
   shader-specific guards, material DMA and generic cache ownership. User reports
   FPS dropped. This identifies the group, **not which member caused it**.
4. User redirected removal/testing to MAIN before brightness-only/movie-only
   comparisons. Those later tests were not run.
5. Main never contained that Test A 64-byte merge implementation. Removing main's
   U3-specific guards was therefore not an identical A/B comparison.
6. The separate FPS_ISOLATION note still says Pending, but the subsequent chat
   supplies the result: FPS dropped. Do not repeat that stale Pending status.
7. User later confirms DOF works and reports blue-texture corrections preceded
   black guns. Neither observation identifies pub code as the gun fix.

## Exact main rollback, verified against saved source

| Removed or changed | Classification | Restore decision |
|---|---|---|
| `vk_pipeline_cache.cpp`: `7fdd6f1e` first-compile deferral and missing-writable-output permutation checks | U3 skinning/pub guard | Keep excluded. It can skip or defer work; no isolated safe/FPS result. |
| `specialization.h`: that shader's resource-presence bitset equality override plus `ResourceMask64` / `HasAllWritableResources` helpers | U3 skinning/pub guard and diagnostics | Keep excluded with the shader-specific policy; not missing general ownership protection. |
| `lower_buffer_format_to_raw.cpp`: U3 `7fdd6f1e` reserved-nibble descriptor substitution | Pub-specific recovery | Keep excluded. Generic unsupported-format null-load/no-store behavior remains. |
| `shader_info_collection_pass.cpp`: U3 fragment `c6ee45bb` allowed live GPU constant-table reads while global DMA is off | **Distinct material-read exception, grouped into pub Test A/rollback** | Candidate for an isolated U3-only test, not a proven gun fix and not automatically FPS-neutral. Do not enable global DMA. |
| `vk_pipeline_serialization.cpp`: U3 shader cache compatibility version | Cache invalidation for changed compiler behavior | Do not restore old version/code. Current versions U3 `2026101803`, other titles `12`; metadata `8`, pipeline keys `5`. |
| 64-byte shadow merge | Separate build only; main never had it | Nothing to restore in main. Ordinary upstream bytewise merge remains. |

The material exception is the only separate material-behavior change in these
five verified rollback files. That is not proof it is the only missing fix in
the project, or that restoring it will repair the user's guns.

### Why the material exception needs an isolated test

`c6ee45bb` is not the same program as the pub compute shader `7fdd6f1e`.
The exception changes where the shader reads its constants, so it is plausibly
relevant to stale material data. It also causes GPU DMA resources/synchronization
to be used; the group-level FPS test did not measure its individual cost.
Earlier captures' candidate gun programs were `e23c9e31` / `3031e8c2`, not a
confirmed `c6ee45bb` weapon draw. Restoring the exception is a test, not evidence
that this user's gun cause has been identified.

The general emitter correction **remains**: `EmitReadConst` follows
`ctx.info.uses_dma`. That is different from automatically enabling DMA for the
one shader. The synthetic material-SRT test checks the emitter, not whether
normal shader analysis enables this removed exception.

## Useful fixes already present: do not add duplicates

| Retained mechanism | Source evidence |
|---|---|
| Cached specialization points to its owning Program | `vk_pipeline_cache.h`, both `spec.info = &info` assignments |
| Resource-vector length safety | `specialization.h`, `operator==` checks buffers/images/samplers |
| Generic format safety | `lower_buffer_format_to_raw.cpp`, `IsUsableBufferFormat` guard |
| SRT fault/offset/stack recovery | `flatten_extended_userdata_pass.cpp`, `srt_codegen.h` |
| Save and recognized movie handoff | `vk_rasterizer.cpp`, `RequestSaveDataHandoff`, `PrepareGuestStateHandoff`, movie-arena handling |
| CPU-owned buffer refresh preserving GPU/shadow pages | `buffer_cache.cpp`, `RefreshCpuOwnedForHandoff` |
| U2/U3 brightness/exposure | `vk_pipeline_cache.cpp` host replacements; rasterizer target tracking; presenter gamma |
| Resolution-independent DOF removal | Rasterizer mask matcher uses `Regs()` snapshots and flushes clear barriers; user confirms working |
| Blue-texture ownership/hash/layout fixes | Texture cache and `coherency_policy.h` |
| Buffer-to-image alias repair | Range overlap in `InvalidateMemoryFromGPU`, notifications after both successful scalar HLE paths; newest visual test pending |
| EXEC-aware lane selection | Translator, IR, ballot/shuffle backend and capability collector; not a confirmed black-gun cure |
| Centered save/load/overwrite UI and pic0 artwork | `gpu/shim/bbport_overlay.cpp`, matches New folder (2) |
| Treasure guards, sampler lifetime, legacy RSQ, MP3 and runtime diagnostics | Already ported; see MAIN_FIX_AUDIT and FINAL_GUN_AND_MISSING_FIX_AUDIT |

## Retained but not enabled at every boundary

Decoder **reset/delete** handoff exists but remains opt-in using
`UNCHARTED_MOVIE_END_HANDOFF=1`. This is separate from ordinary save hooks,
decoder-start cleanup and recognized movie-arena transitions, which are active.
It was not deleted by the five-file pub rollback. Enabling it permanently adds
transition work; no isolated proof that it fixes guns or is FPS-neutral.
It does not represent a universal death/checkpoint notification API.

## What still needs to be ported or tested independently

| Priority / item | Why | Pub dependency? |
|---|---|---|
| First: verify newest buffer/image alias repair | It directly addresses a missing notification that lets unchanged CPU hashes hide newer buffer contents. Keep blue protections, test guns/FPS together. | No |
| Isolated `c6ee45bb` material exception | Actual collateral material change identified in the pub-group removal. Restore only in its own measured U3 test if needed. | Distinct behavior; previously packaged with pub, no isolated result |
| GPU-written resource-table pre-walk synchronization and coherent general WriteThrough | Reference handles GPU-owned tables at consumption, beyond main's bounded copy helper. | Not dependent on our removed pub shader patches, but depends on coherent cache ownership/threading |
| Complete scalar-HLE layout guards | Reference refuses CPU emulation for swizzled/thread-indexed/non-dword/multidimensional layouts. | No |
| Protected EOP result queues plus ordered recorder/fences/flips | Reference U1 ray/U2 copy64 result correctness, floating/reload/MT behavior. Port as a coordinated system. | Shared engine path also used by reference pub fix; cannot turn one flag on safely in isolation |
| CPU backing-cache fast paths / readback pruning | Missing portions of reference performance work; not recovered by simply setting an already-zero optimization mask to zero. | Dependencies on memory/ownership, not pub shader hashes |
| Complete guest-resolution/movie layout integration | Still different from scaling/proxying guest targets. Working DOF removal must remain. | No direct pub shader dependency; separate feature |

The reference's actual pub/crash solution also includes shared readback/ownership
changes; our old shader guards/merge helper are not the same implementation.
"Do not restore the pub group" does not imply discarding every shared correctness
mechanism that happens to help its pub scene too. Keep them separately scoped
and tested instead of importing its whole engine by name.

## Earlier removals that were NOT proven pub collateral

These were removed in earlier simplification/FPS experiments, before the exact
five-file pub rollback: character/influence/cloth clamps; extra scalar/global
readback policies; independent-vblank pacing changes; GC throttling; worker spin
backoff; U2 descriptor-recovery guesses; experimental compute-fence/ASC/copy64
wait bypasses. The chat reports repeated unchanged FPS/floating for several of
these tests. Do not restore them as if Test A proved them harmless or necessary.

The new generic SRT recovery and specialization ownership fixes were restored
later and are present now. Historical documents saying the whole old experiment
was removed must not be read as evidence these later corrections are missing.

## Recommended sequence

1. Confirm gun colours, blue textures and warmed FPS with the newly installed
   alias correction, same U2/U3 save/camera/settings.
2. If still black, capture actual affected GPU texture/vertex/material state;
   existing CPU/ring captures do not prove GPU texel contents.
3. If U3 material-table evidence points to `c6ee45bb`, isolate just that exception
   against the saved pub-off baseline. No merge/descriptor/skinning/pacing bundle.
4. Port remaining consumer-side coherency and result/fence dependencies as their
   own validated changes, followed by death/reload and steady-scene FPS tests.

Audit conclusion: **there is no verified list of universally safe fixes to
blindly re-add**. One specific collateral material exception was found; most
generic protections are already retained, and other omissions require new,
coordinated integration rather than undoing the pub removal.
