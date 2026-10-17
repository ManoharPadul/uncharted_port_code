# Repository sweep and save/chapter texture corruption

Follow-up implementation: see `SHARED_TEXTURE_FIXES_2026-10-17.md`. The audit below
records the pre-implementation state; its missing-fix entries are historical.

Audit date: 17 October 2026. Main source: `F:\Uncharted_Native`.

## Scope and limitations

Queried the live default-branch HEADs of the 17 unique repositories the user supplied.
Compared the existing bc160201983 clone and main source; created no-checkout,
45-commit shallow reference clones of eight other distinct projects under
`F:\Uncharted_Repo_Audit_20261017`. Reviewed recent histories, relevant patches,
and project status notes. This is a targeted current-tip audit, not an exhaustive
review of every historical commit, branch, issue, or instruction in every project.
No foreign build scripts or binaries were executed.

No renderer/runtime changes were made in this audit. The running cinematic-skip
test and all saves/settings were left untouched. Existing uncommitted main changes
were preserved. Release-note performance figures are not benchmarks of this build.

## Repository inventory

| Repository | Default tip inspected | Finding |
| --- | --- | --- |
| [Supermedo/uncharted_pc](https://github.com/Supermedo/uncharted_pc) | `68c8cf9` | Same upstream baseline as the native port; no newer default-branch commit. |
| [BaraaZ95/uncharted_pc](https://github.com/BaraaZ95/uncharted_pc) | `68c8cf9` | Identical default-branch commit to Supermedo. |
| [saulob/uncharted_pc](https://github.com/saulob/uncharted_pc) | `68c8cf9` | Identical default-branch commit to Supermedo. |
| [sid1552/uncharted_pc](https://github.com/sid1552/uncharted_pc) | `68c8cf9` | Identical default-branch commit; independent work may exist in other refs/issues, not established by this HEAD. |
| [hugouchoasborges/uncharted_pc](https://github.com/hugouchoasborges/uncharted_pc) | `68c8cf9` | Identical default-branch commit to Supermedo. |
| [bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port](https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port) | `2ed0d8f` | Most directly relevant coordinated U2 readback/fence and floating fixes. Prior detailed comparison is in UPSTREAM_FIX_AUDIT_2026-10-17.md. Still documents Sully shirt flicker and CPU-limited heavy scenes. |
| [spacepepperoni/uncharted_Linux](https://github.com/spacepepperoni/uncharted_Linux) | `5496716` | Distinct texture ownership, backing-write invalidation, VRAM-pressure and partial-height-view changes. Not all Linux changes apply to Windows. |
| [Pepin208/uncharted_pc_linux](https://github.com/Pepin208/uncharted_pc_linux) | `1d02741` | Concrete U1 texture corrections, 64-byte shadow merging, oversized recorder payload fallback. |
| [vander-x/uncharted_pc_linux](https://github.com/vander-x/uncharted_pc_linux) | `7d9417b` | Recent history primarily README/Linux work on the older 0.3.1-era tree; no additional recent general gameplay fix identified in reviewed history. |
| [zorde23/ucndc_pc](https://github.com/zorde23/ucndc_pc) | `5181058` (`uc3`) | Different, newer GPU-core baseline and a coordinated precise/async-readback pipeline. Reports U3 improvements; documents an unresolved U2 train timing problem with compute-pipe plus async readbacks. Not a safe blanket transplant. |
| [FelipePrado0/gow3_pc](https://github.com/FelipePrado0/gow3_pc) | `1436e7e` | Useful shared texture-cache optimizations and backing-write fixes. God of War III shader hashes/engine patches are not Uncharted fixes. |
| [AjncSystem/ShadowOfTheColossus-PC](https://github.com/AjncSystem/ShadowOfTheColossus-PC) | `70bb438` | AMD subgroup-stage restrictions and WQM semantics merit separate investigation. Not a demonstrated fix for our NVIDIA U2/Sully symptoms. |
| [boykopovar/AnyPS5](https://github.com/boykopovar/AnyPS5) | Remote `fd9e577d`; clone advanced to `2d16248a` during audit | Active PS5 relinker/PRX/runtime and separate shader architecture. Recent denormal, buffer/view lifetime and PS4 VideoOut work are research leads, not drop-in fixes or evidence of Uncharted resolution. |
| [chenxiao07/KytyPS5](https://github.com/chenxiao07/KytyPS5) | `0b2a449` | Demon's Souls-focused PS5 branch: VRAM budgeting, static pipeline store, ADD_TID correctness. Different architecture; no proven portable Uncharted patch identified. |
| [ManoharPadul/ShadPS4_Code](https://github.com/ManoharPadul/ShadPS4_Code) | `e4e388051` | Important ownership-preserving save/movie/frontend handoff differs from the current native implementation. Inspect committed objects, not conflicted local source. |
| [ManoharPadul/uncharted_port_code](https://github.com/ManoharPadul/uncharted_port_code) | `1716f4d` | Same committed HEAD as main local source, but local working tree has many additional uncommitted fixes; remote is not the complete current test build. |
| [ManoharPadul/uncharted_nathan_drake_collection_pc](https://github.com/ManoharPadul/uncharted_nathan_drake_collection_pc) | `28788a5` | Distribution/documentation repository, not an additional GPU implementation found in this audit. |

## New symptom: U2 textures corrupt after switching saves/chapters

User screenshot shows blue patches on the statue at the U2 title screen. The user
reports loading another save and then returning to the previous chapter triggers it.
The image establishes the visible corruption, not which resource or write caused it.

### Strongest transition-specific lead: own committed shadPS4 fix

[`e4e388051`](https://github.com/ManoharPadul/ShadPS4_Code/commit/e4e388051e21938c531d85db0eaa7c553a95d838)
changes save/movie/frontend transitions to retain GPU-authored data and retire only
CPU-authoritative cached identities. Its comments explicitly warn against publishing
old-scene readbacks into pages already reused by the incoming scene. It also clears
predicted readback/snapshot state in the relevant frontend retirement path.

Main's `BufferCache::PrepareForGuestStateHandoff()` instead loops all GPU-modified
ranges and calls `ReadMemory` followed by `ForceUpload`. Save, arena-unmap and the
new opt-in decoder-end test use this helper. This is a real implementation mismatch;
it is **not proof** that this call produced the screenshot. It must be tested against
the exact save-switch sequence. Simply deleting all readback can break CPU-visible
results; preserving ownership requires coordinating cache identities and tracking.

Local reference worktree
`E:\shadps4\_worktrees\uncharted-pr5047-integration-20260920` currently contains
unmerged buffer-cache, rasterizer and texture-cache files. Do not copy those live
files wholesale. The audit used `git show e4e388051:...` for committed evidence.

### Additional confirmed missing mechanisms

1. [`spacepepperoni 19e6c5f`](https://github.com/spacepepperoni/uncharted_Linux/commit/19e6c5f7c4c928fbe349415d8e7335dbc58b98a6):
   writes through physical/backing memory notify the texture cache, then invalidate
   overlapping CPU-backed images under the cache lock. Main's `TryWriteBacking`
   returns directly and has no `NoteBackingWrite`/`ApplyBackingWrites` mechanism.
   This directly concerns reloaded textures not noticing memory changed.
2. [`spacepepperoni 4f5a95a`](https://github.com/spacepepperoni/uncharted_Linux/commit/4f5a95a2e383d6ce09483ef4ffc33b212fcde50a):
   use matching hash ranges for MaybeCpuDirty checks and initialize per-mip upload
   baselines so stale CPU memory does not overwrite GPU-authored images. Main still
   hashes the full image when marking and only initial pixels during refresh, and
   records mip hashes only in the already-GPU-modified case.
3. [`Pepin208 1d02741`](https://github.com/Pepin208/uncharted_pc_linux/commit/1d027419b0725e13148b2b666a3edcdc6eecface):
   check both mip and layer containment, and associate stencil only with compatible
   images. Main still uses lexicographic extent comparison and address-only stencil
   association. Reported upstream for U1 blue textures; shared-code relevance to U2
   is plausible, but not yet verified for this scene.

These are independent candidate causes and should be isolated rather than merged
all at once and described as a confirmed screenshot fix. Clearing caches is not an
established remedy for corruption introduced during a live save/chapter transition.

## Other actionable findings

| Candidate | Current main status / caution |
| --- | --- |
| Pepin `4971975`: 64-byte CPU/GPU shadow merge | Main retains byte-wise shadow comparison. Reference reports U3 pub allocator corruption fixed in a short test; block granularity changes ownership assumptions and needs partial-store tests. |
| Pepin `d628e42`: oversized deferred payload fallback | Main still asserts `bytes + 1024 <= RecordChunk::Capacity`. Real missing defensive path; related to large barrier batches, not proof of the current mesh assertion cause. |
| Linux `889597d` / GOW3 `b646683`: partial-height integer image views | Missing in main. Avoids repeated image creation for qualifying integer-coordinate bindings; needs cache-key changes, never enable for normalized sampling indiscriminately. FPS benefit in our scenes unmeasured. |
| Linux `e097e6a`, `a6a2ad5`: backing fallback and budget-aware texture placement | Main has Vulkan budget queries, but not this full allocator/backing/placement bundle. Sparse buffers can prohibit system-memory fallback on NVIDIA. Reference explicitly says the 4 GB case was not yet tested. |
| Linux `d976ca3`/`ec79df7`: planned-grid frame limiter | Different from the removed independent-vblank experiment. Optional future A/B only; do not silently re-add pacing changes the user removed. |
| Linux SRT recovery commits | Main already has its newer nonpermanent recovery mechanism and dedicated regression test. Do not replace it with permanent faulting-instruction patches. |
| bc U2 copy64 + precise EOP publication + MT fence retirement | Partly missing as a coordinated system; see prior audit. Disabling CPU HLE alone is insufficient and earlier readback removal regressed death/reload. |
| zorde scalar-copy cache invalidation (`c342d5d`) | Resolves source reads and invalidates destination before a backing write. Candidate for stale materials, but coupled to that branch's precise-readback plumbing and default-off options. |
| AnyPS5/Kyty shader preloading | No universal ability to discover every Uncharted runtime shader before play. Cached pipeline warmup is distinct from complete first-run coverage; their PS5 caches cannot be copied into this PS4 renderer. |

## What is NOT established as solved

- Current U2 crash on pressing cinematic Skip (`GetSubMeshInstance`): test pending.
  bc's status associates the same assertion family with treasure-effect invalid
  descriptors, but main already has adapted guards; the trigger alone does not
  establish the same cause.
- Exact U2 chapter-switch blue textures: candidates above, not yet reproduced/fixed.
- All Nate/NPC floating, train timing, or death/reload variants.
- Sully cloth/hair physics. bc still lists shirt flicker; zorde's broad visual claims
  do not demonstrate this exact chapter/character case.
- Universal stable 60 FPS, 120 FPS, or zero stutter. bc reports CPU-limited heavy U2
  scenes; GOW3/SotC/PS5 numbers do not transfer to Uncharted.
- Last-selected save on every game-driven Continue path, or all in-game settings
  persistence. No newly verified universal fix for these was established in this sweep.

## Recommended order after the current test

1. Record skip-test result and save-switch reproduction separately; retain the log.
2. Build isolated texture invalidation/hash/containment tests, including GPU-owned
   resources and reused addresses. Compare the exact chapter sequence.
3. Adapt committed ownership-preserving transition semantics if the above does not
   resolve the reproduction; never copy the conflicted shadPS4 files directly.
4. Integrate the coordinated copy64/readback/fence bundle for floating, separately
   from the texture fix and FPS profiling.
5. Evaluate recorder safety, partial-height views and VRAM policies with measurements.
   Keep requested DOF removal, custom UI, version and saves unchanged.
