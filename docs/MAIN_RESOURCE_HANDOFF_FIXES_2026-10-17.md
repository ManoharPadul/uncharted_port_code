# Main build: resource handoffs and memory pressure

> Historical notes only: these experiments were removed from the current build.
> See `MINIMAL_FIX_SET_2026-10-17.md` for the active retained fix set.

Changes in `F:\Uncharted_Native`:

- Correct generated SRT arithmetic for an immediate value shifted by a dynamic offset.
- Balance the generated stack when a child resource-table offset cannot be flattened.
- Handle temporarily missing SRT tables by clearing their flattened output for that invocation.
  A failed load no longer permanently patches the cached walker to return zero, so resources
  can become valid again after a save, death/restart, or scene handoff.
- Migrate old shader metadata selectively: keep shaders without generated resource walkers;
  regenerate legacy walkers without loading their stale code into the JIT arena.
- Preserve every CPU-visible EOP output. The previous 256-entry limit could silently drop
  results in crowded scenes. Page ranges now merge on insertion.
- Use exact tracker-page readbacks for small scalar-copy sources, preserving GPU ordering
  without copying unrelated data from a 512 KiB neighborhood.
- Advance texture/sampler ages on every submission even when collection is throttled.
  Critical pressure now accepts younger eviction candidates, and non-evictable tiled images
  no longer consume the allowance before reclaimable images can be visited.

These changes repair resource and synchronization paths used by the existing game simulation;
they do not replace cloth physics or disable character rendering.

Validation: `resource-handoff-test` exercises generated SRT code for multiple dynamic shifts,
null-to-valid resources, transient fault recovery without code mutation, 600 distinct queued
outputs, range merging, and legacy cache migration. In-game crowd FPS, cloth deformation,
train clipping, and repeated death/reload still require testing at the affected saves.

Legacy shaders that used an SRT walker rebuild once. Existing saves are not modified by cache
migration. Shader compilations during the first visit to an area must be distinguished from
steady-state frame time when comparing performance.

## U2 verification and follow-up

User verification: death/reload did not crash, but train floating/clipping and low FPS remain.
The first verification log records sustained 33-35 FPS, about 2,753 draws/frame, no shader
compiles, and roughly 23% stage-A draw-pipeline wait time. Shader warmup is not the cause of
that measured steady-state slowdown. This is not a claim that every death/reload crash is fixed.

- Experimental `BB_PIPELINED_COPY64=1` matches copy64 scheduling to the executor's existing
  title/override selection. GPU-only copy can omit the CPU-HLE drain; actual guest-memory HLE
  keeps that drain. OFF by default after unsuccessful gameplay verification.
- Experimental `BB_ASC_LOCAL_REGS=1`: ASC queue-local compute-register writes and no-ops
  no longer drain the draw recorder. OFF by default; no demonstrated FPS benefit yet.
  Compute dispatches, DMA, shared register writes, waits and fences retain their ordering.
  Unset/0 restores the conservative register-packet drain (padding remains a no-op).
  The recorder already consumes private ComputeProgram snapshots.
- Compile-time regression checks cover copy64 GPU/CPU classification and local-register
  boundaries, empty writes, crossing writes and overflow-sized writes.

AnyPS5 architecture was reviewed as a reference, not copied wholesale:
https://github.com/boykopovar/AnyPS5/blob/main/docs/dev/ARCHITECTURE.md
Its PS5 AGC/RDNA libraries are not drop-in replacements for this PS4 GNM/GCN renderer. Both
projects use cached shader variants and pipelined recording; no proven AnyPS5 Uncharted fix
was identified in this review. The two changes above repair this renderer's own wait paths.
New FPS and ground-contact results still require the same-save gameplay comparison.

Second user verification: FPS still low and floating remains. Later log samples show 25-27
FPS with 32-34% GPU-tick waits, versus approximately 0% GPU-tick waits in the initial samples.
Draw counts vary, so these are not controlled benchmark gains/regressions. Both experimental
changes are disabled by default; they must not be advertised as a successful performance fix.
Next controlled run: `BB_DRAW_PIPE=0`, same save/resolution, to isolate recorder concurrency.

Third verification: user reports both symptoms unchanged with `BB_DRAW_PIPE=0`. The inline
recorder log also contains 16-18 FPS samples and approximately 29-34% GPU-tick wait time.
That override is not made a permanent setting.

## Compute-fence handoff and batching test

- Pending CPU-visible shader results were published at graphics EOP only. ASC RELEASE_MEM
  fences now perform the same readback before exposing the completion label/interrupt.
  This closes a code-level ordering gap; whether it causes the train symptom is unverified.
- Disjoint result downloads now share one staging allocation and one scheduler Finish at
  each fence, rather than one Finish per range. Empty GPU result sets do not submit/wait.
  Arena splitting, actual GPU-written subranges and guest-shadow preservation remain.
- The existing single-range DownloadMemory path uses the same packing/writeback helpers.
- Regression checks pack 600 reads across two arena bases, verify non-zero staging offsets,
  alignment and non-overlap, and reject invalid/overflowing ranges.
- With BB_FRAME_STATS=1, `CPU result handoffs` reports graphics/compute fence counts,
  ranges, bytes, batched waits and elapsed time every five seconds of active handoffs.

Runtime compile and layout tests do not prove that all gameplay deformation or FPS issues
are fixed. Verify the train save, switching saves and death/reload before accepting this test.

Fourth verification: both FPS and floating unchanged; death/reload still works. Active train
samples report ZERO compute result-fence handoffs, so the ASC ordering gap does not explain
this reproduction. Graphics-result readbacks consume 1.37-1.63 s per five-second window for
roughly 0.6-2 MB of data (306-363 batched waits). This is measured synchronization latency,
not bandwidth or shader compilation. A temporary `BB_COPY64_EOP_READBACK=0` run isolates
the optional U2 readback's cost, without changing U1 raycast readbacks or normal settings.
Do not advertise the compute-fence change as a confirmed fix for this train reproduction.

Fifth verification: disabling copy64 result readback did not improve symptoms and death/reload
crashed. Do not persist that diagnostic override. The crash symbolized against the matching
unstripped runtime at RVA 0x263cdd resolves to StageSpecialization::operator==, line 236,
dereferencing info->pgm_hash. LoadPipelineStage constructed a temporary Program per cached
permutation and inserted its spec into an existing permanent Program without rebinding info.
That left a dangling pointer once the temporary was destroyed. AddPermut and InsertPermut
now bind cached specializations to their owning Program. Mismatched resource-list lengths
are also rejected before indexed matching. A regression test destroys 32 temporary Programs,
forces module-vector growth, then matches every stored specialization; it also checks unequal
buffer/image/sampler layouts in both directions. No cache-file deletion is needed.
The readback-disabled experiment coincided with this crash; it does not prove causation.

Sixth verification: with the permutation ownership fix and normal copy64 EOP readback,
the user confirms death/reload works. The log ends with normal Window closed, without
the prior specialization-pointer fault. Train samples still show 18-22 FPS. This establishes
one successful reproduction test, not a guarantee against every crash.

Next one-shot correctness diagnostic: enable BB_SCALAR_COPY64_CPU=1,
BB_SCALAR_COPY_SMALL_SYNC=1 and BB_SCALAR_COPY_INVALIDATE=1. This forces small character
copies through source/destination synchronization and destination invalidation before the
CPU copy. It is deliberately not a performance default and may be slower. Leave normal
copy64 EOP readback on and keep the tested permutation ownership fix. The result is intended
to isolate stale character-copy data, not to claim a completed floating or FPS fix.
