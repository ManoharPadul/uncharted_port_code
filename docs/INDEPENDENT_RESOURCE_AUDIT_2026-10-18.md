# Independent resource investigation — 2026-10-18

## Scope and checkpoint

The pre-investigation source was pushed to `ManoharPadul/uncharted_port_code`,
`main`, commit `e005ccf`. New work is on
`codex/local-resource-investigation-20261018`. No implementation was imported
from another repository for this investigation. Game dumps and captures remain
local and are not source-control assets.

## Symptoms are not yet confirmed repaired

- U2/U3 black weapons persist according to the user, including with the retained
  blue-texture corrections. Previous CPU-side material captures contain data but
  do not establish what bytes the GPU actually sampled.
- Nate/NPC floating and clipping remain reported, including train save changes
  and death/reload transitions. Do not bypass required result publication fences
  or change scalar HLE eligibility speculatively.
- The earlier broad U3 pub fix group remains excluded because the user measured
  a substantial FPS regression. It has not been restored by this work.
- Crowd-scene FPS has not been measured with this new build. No 60-FPS guarantee
  follows from synthetic tests.

## Original implementation

### GPU-alias dirty state takes precedence over CPU hashes

Found a concrete conflicting-state bug in `RefreshImage`: with `MaybeCpuDirty`
and `GpuDirty` both set, unchanged CPU backing bytes returned early before the
GPU alias refresh. The earlier overlap-notification correction alone therefore
did not cover this path. The hash shortcut now requires **no** pending GPU alias
write. All eight flag combinations have compile-time policy checks; integration
checks verify the real refresh uses the policy. It adds no readbacks or waits
and avoids hashing when a GPU refresh is already mandatory. This repairs the
state handling, but its effect on the reported black weapons remains unverified.

### Bounded GPU resource snapshot

`UNCHARTED_CAPTURE_GPU_BYTES=1`, an explicit `BB_CAPTURE_DIR`, and an armed frame
capture are required. Default selected shader hashes are investigative candidates,
not proven weapon identities. The tool downloads actual bound buffer ranges and
eligible sampled image mips through staging storage without publishing bytes to
guest memory or replacing materials. Limits: 32 resources, 4 MiB per resource,
32 MiB per capture, 64 KiB per buffer. It deduplicates resources within a capture.
Files include a session stamp to preserve evidence across process restarts.

Capturing synchronizes the GPU and stalls the selected frame. Do not benchmark
capture mode. Normal launches do not enable the download path.

Use `Diagnose-GPU-Resources.cmd`, load the affected scene and aim the weapon, then
run `Capture-GPU-Resources-Now.cmd`. Evidence goes under
`user/gpu-resource-diagnostics`. Do not commit raw game-resource bytes.

### Mapping-query memo

A small thread-local positive-only memo caches already verified mapped ranges.
Owner IDs and generation stamps distinguish rasterizers and invalidate entries
on map/unmap. The existing locked interval lookup remains the fallback. This does
not pin memory, skip GPU fences, or change readback ownership. Set
`UNCHARTED_MAPPING_MEMO=0` for an A/B comparison.

CPU reference/policy tests pass. A synthetic 200,000-query helper benchmark
measured approximately 7.25 ms for interval lookup versus 0.18 ms for memo lookup;
this is not a production frame-time or FPS measurement.

## Local game-data evidence

An old pub log faults at guest offset `0xd9c59b`. Read-only disassembly of the
local CUSA02320 v1.02 prepared U3 executable shows `mov 0x4(%r14),%eax`, followed
by comparison with marker `0x4ababeef`, within a pointer walk. The old log omits
R14, so the invalid pointer's source is unknown. Skipping the instruction or
silently null-guarding it would mask corruption, not establish a repair. A new
fault with the current full-register logger is needed.

The launcher's `UNCHARTED_READBACKS` setting and backend's `BB_READBACKS` selector
also need separate reconciliation: the saved UI value alone does not establish
effective GPU readback mode. This investigation does not silently change that
setting.

## New U2 train assertion

The new 2026-10-18 U2 log ends at guest `int 0x41` offset `0xc47e31`, after
repeated transitions through SAVEDATA02P and SAVEDATA021. The game's assertion
is `iSubMesh < m_numSubMeshInstances`; the captured index is 11. Disassembly
shows a render-queue path compares it with the mesh instance count before
indexing the instance array. The existing log omits that count and its source
allocation, so it cannot distinguish stale renderer state from malformed scene
data. Bypassing the assert would let the invalid index reach the array access.

The fatal logger now has a crash-only check for this U2 v1.02 instruction. It
reads the index and count from the same addresses used by the bounds check and
prints them with the object offsets. It adds no per-frame work. A crash or a
successful recovery still needs visual testing; this instrumentation is not a
fix by itself.

## Validation

- GPU capture budget and mapping memo CPU tests pass.
- Structural checks confirm capture requires explicit opt-in and does not write
  downloaded resource data back into guest memory.
- Real Vulkan scene-resolution tests pass through 4K, including mip views.
- Real Vulkan snapshot tests recover an exact known image and 64-byte buffer,
  deduplicate the image, and pass with guest backing access stubs that abort.
- Fixed a test-only Vulkan-Hpp debug/release ABI mismatch. Test assertions remain
  enabled through an explicit test check; production behavior is unchanged.

No live affected-scene capture or gameplay verification was possible while the
user was away. Keep the last installed runtime for direct comparison. Remaining
work is to capture the bad material, trace its data producer/ownership transition,
and correlate current full-register crash logs and crowd frame-time measurements.

## Follow-up U2 train log at 04:42

The newest pasted log (04:42:34) is the same U2 CUSA02320 v1.02 build, loading
SAVEDATA021 in the train area after several SAVEDATA02P/SAVEDATA021 handoffs.
It ends while the game is still running; it contains neither a crash nor the
new `U2 submesh assert data` line. It also contains no `Frame capture` or `GPU
resource capture` output. It reports FSR 3.1 frame generation at 2x, with the
scene at 1920x1080 and output at 2560x1440. The user confirms floating and black
guns remain. Thus this log confirms the symptom but does not isolate its cause.

The package runtime hash remains the pre-instrumentation build; the new crash
logger is compiled in `out/` but has not been installed because the launcher and
runtime processes still hold the package open.

## Installed test package

Refreshed `F:\Uncharted_Native\dist\uncharted-windows` with runtime SHA-256
`5703B74B2A276C8E0E784FC0CE4773D727293083E678805B9F540685C1A0C0CC`.
The prior runtime is retained in
`out/rollback-before-resource-investigation-20261018/uncharted-runtime.exe`
(SHA-256 `6D8E45EB4FF455C6E87B2079B0AE710910422B5B0EF4CD7A24CA91225F735B77`).
Saves were preserved; `uncharted.ini` and `input.ini` hashes did not change.
The separate `F:\New folder (2)` runtime hash did not change.

Additional passing checks: material copy, handoff refresh, transition cleanup,
texture coherency, movie session, resource validation, EXEC-lane shader,
material SRT shader, eleven Python contract checks, two launcher persistence checks,
and `git diff --check`.

The separate `test_run_settings.py` shell restart suite is **not green on this
Windows environment**: five tests produced two failures (CRLF-valued shell
settings/live-resolution expectations) and one error (WinError 1314 while
creating symlinks). No unrelated launcher-shell behavior was changed or hidden
to make that suite pass. The Windows packaged launcher uses its existing path.

## Subsequent PSARC and ownership correction build

See `PSARC_OWNERSHIP_CPU_REPORT_2026-10-18.md` for the newly located shadPS4
performance reports, verified archive indexes/blocks, upstream read/alias/GC
corrections, partial readback ownership repair and optional idle-worker test.
The main package runtime was subsequently replaced while closed with SHA256
`9A1B89D23710E701FA09D2E0E552A4D3CCF63C746C020F5A943E3C040D87688E`.
This supersedes the older installed hash above. Gameplay validation remains pending.

Final reviewed table-sync candidate runtime subsequently installed as SHA256
`6801FB95774E4688AD23183B6F952FA8C4F0970A7140110BAF00F23EC6422384`.
The candidate is opt-in through Test-SRT-Material-Sync.cmd, U2/U3 only. CPU worker
headroom is now default-on at the user's request. See the two October 18 resource
reports for tests and limitations; affected-scene validation is still pending.

The package tool reports the optional DLSS bridge is absent; this build must not
be advertised as providing functional DLSS. Normal FSR availability is unchanged.
