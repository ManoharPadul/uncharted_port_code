# PSARC, GPU ownership, CPU headroom and pacing

Target: F:\Uncharted_Native. Upstream fetched on October 18:
Supermedo/main b787c1068c3a9a9ba3ec43dd8086af2bf7d35c7d.

## Located performance reports

`E:\shadps4\FPS_BOTTLENECK_REPORT_FOR_EXTERNAL_REVIEW_2026-08-09.md`
records U3 market at 27–34 FPS, U2 dense combat at 25–32 FPS and a light train
view around 58 FPS. The recorded bottlenecks are pipeline/resource-table setup,
resource binding and ordered GPU-to-CPU publication. Their timings overlap.
Changing resolution/FSR did not remove that dense-scene limit.

Hot U2 vertex programs: 2d71d1cd, e8b42d36, f215cee1, aab8a9a6.
U3 resource-table hotspots: d701fef2, 9c5bc27c, 713b51cd. Compute 8f067540
is a real character-skinning producer; skipping it corrupted characters.

`E:\shadps4\diagnostics\performance-log-review-20260912.md` records zero
new pipelines/permutations during the slow warmed interval. Shader setup and
readback work are distinct from shader compilation; preloading cannot remove
the measured steady-state dependencies. The September 10 skinning report found
no NaN/Inf positions in its sampled primary skinning outputs. It did not establish
correct upstream cloth inputs or identify the visible bad mesh.
These historical reports do not measure the current native executable.

## Archive checks

The guest archive reader accesses PSARC through /app0, already mapped to the
selected dump root. Host mounting/extracting archives over the dump is unnecessary.
Added read-only tools/inspect_psarc.py and checked all blocks/indexes of seven
CUSA02320 archives: U1/U2/U3 bin.psarc and core.psarc, plus U2 uiextra.psarc.
All structure/decompression/length checks passed. This is not a checksum against
a known-good dump for uncompressed payloads.

U2 bin/core/uiextra contain 640/89/240 entries. Missing gun effect1 sidecars are
absent from their indexes; authoritative actor packages such as
actor27/ps4/beretta-pistol.pak exist. Custom shadPS4 file_system.cpp explicitly
identifies effect1/*.bin as optional probes following authoritative packages.
Their absence does not establish the cause of black gun materials.

## Implemented corrections

- File reads now finish short host transfers, adapting upstream 27beda5.
  Remaining pages are touched again for GPU-protection races; EOF/permanent
  errors stop, EFAULT retries are bounded and EINTR retries. Standard input
  retains single-read semantics; negative positioned offsets/overflow fail.
  Upstream links incomplete reads to U2 ReadSync/submesh loading failures.
- Partial GPU readbacks now retain neighbouring GPU byte ranges/page bits and
  shadow snapshots. Dirty ranges are retired only after successful publication.
  Changed CPU runs are merged into staging before one backing write, replacing
  per-byte restoration calls. Existing byte ownership semantics are retained.
- Scoped upstream 2126525 alias policy: writable descriptor capacity no longer
  invalidates interior image aliases. Known exact DMA/scalar/material copies
  still notify every overlapping image, including GPU scalar fallback; GDS is
  excluded. GPU-dirty precedence and blue-texture protections are retained.
- Upstream e419a19 critical GC age changed 160 to 40 ticks, below ordinary
  pressure's 80. Registered-image guest-byte reporting was added; existing
  GPU-owner eviction protections remain. The supplied U2 log crosses its
  critical threshold while the old critical pass admits no younger images.
- Backend now honors the launcher's UNCHARTED_READBACKS setting before legacy
  BB_READBACKS, validates values and prints the effective mode. Relaxed remains
  default. Selecting Precise can add synchronization costs; it is not forced.

## CPU and pacing inventory

shadPS4 commit 8a6909b02 reduces ordinary idle worker spinning by entering the
game's existing event wait. Its complete signature matches once in each local
prepared U1/U2/U3 executable. File offsets: 4613f7, b40697, daa6c7 respectively;
these are not runtime offsets.

At the user's subsequent request, worker backoff is now enabled by default.
UNCHARTED_JOB_WORKER_BACKOFF=0 restores the original spinning policy;
Test-CPU-Headroom.cmd accepts the argument `original` for that comparison.
It requires a recognized executable basename and exactly one complete signature;
no/multiple matches leave code unchanged. Native HLE event waits and FPS still
need gameplay validation even though the policy worked in the shadPS4 build.

The existing native generation-stamped 64-set/two-way mapping cache and deferred
CPU-owned material uploads remain. shadPS4 diagnostic caching commit 923b7eb63
addresses its own environment scans; native's inspected draw-pipe/helper flags
run at initialization and most diagnostic selectors are already static.

Native retains upstream 7c884cd: uncapped presets use 480 Hz vblank with a
display-rate limiter capped at 120 unless overridden. The EOP frame-reuse wait
remains. Independent vblank/presentation clocks from update2-stability-pacing
remain absent, matching the earlier user-requested removal.

Additional native CPU reductions: cache launch-time U2/U3 checks in render-state
setup and DOF selection; skip a specialization entry already rejected by the
last-used fast lookup; scan only the base tracking page when alias invalidation
permits exact-base matches only. Known exact copy writes retain full overlap
lookup. Resource data and guest tables are still revalidated normally.

Backing writes now prevalidate multi-VMA ranges before publishing any bytes, with
a single-VMA fast path for ordinary constants/fences. Failed downloads report
failure back to CPU fault handling, rather than reporting the protected fault
handled while leaving the same instruction blocked. Write-fault preservation
stops with a diagnostic if publication fails. Partial ownership is retained.

## Remaining, unproven leads

- Small scalar HLE sources can be image-owned while its checks consult buffer
  ownership. Source-image synchronization needs affected-resource evidence.
- Compute SRT walks can precede queued producers' dirty registration. A targeted
  consumer dependency system is preferable to a global per-dispatch GPU wait.
- Old pub shader/merge bundle remains excluded. Upstream's newer 64-byte shadow
  merge was audited separately, not imported in this batch.
- Upstream EU 1.00 leg-IK patch is not a general floating fix for this U2 1.02 run.
  MOVBE emulation targets older CPUs; float-output NaN guards address pixel blocks
  and are not established as this gun repair. Those changes were not imported.

## Verification and installed package

Native build passed. Focused tests passed: file-read completion, partial shadow
ownership, coherency, worker signature safety, nine alias integration checks and
six independent readback-setting cases. Seven archives decoded successfully.

Initial correction runtime refreshed while the game/launcher were closed:
F:\Uncharted_Native\dist\uncharted-windows\bin\uncharted-runtime.exe
SHA256 9A1B89D23710E701FA09D2E0E552A4D3CCF63C746C020F5A943E3C040D87688E.
Subsequent CPU-default/publication-failure build installed as
SHA256 9265F6AF603898669B937F4C48B1E66F1961C5D80487BBE16B17EA6A0060106B.
Rollback: out/rollback-before-psarc-ownership-20261018/uncharted-runtime.exe,
SHA256 5703B74B2A276C8E0E784FC0CE4773D727293083E678805B9F540685C1A0C0CC.
Configuration hashes unchanged; saves and New folder (2) untouched.

The user reports black guns remain on the earlier correction build. Gameplay/FPS
have not been verified on the subsequent CPU-default build. Black guns, floating,
clipping and all pub/streaming crashes are not declared fixed. First compare
ordinary Uncharted.exe in the same scene; compare the old worker policy separately.
No external push was made in this batch.

## Reference material-table candidate installed

Final reviewed runtime SHA256:
6801FB95774E4688AD23183B6F952FA8C4F0970A7140110BAF00F23EC6422384.
Installed while all Uncharted processes were closed. CPU headroom remains on by
default. New Test-SRT-Material-Sync.cmd enables the U2/U3-only, default-off table
dependency candidate; `off` provides its baseline. No U1 hook or candidate range
locking is enabled. See BLACK_GUN_REFERENCE_MECHANISM_2026-10-18.md for scope.

Full runtime build succeeded. Executable SRT, material-copy, partial-ownership,
worker-signature, backing-memory and texture-coherency tests passed, along with
14 Python SRT/alias integration checks. Independent source review's sparse-map
and fabricated-zero issues were fixed and re-reviewed before installation.
Required libZydis.dll is already present in the package. No game was launched,
so gun appearance and any performance change still require scene comparison.
