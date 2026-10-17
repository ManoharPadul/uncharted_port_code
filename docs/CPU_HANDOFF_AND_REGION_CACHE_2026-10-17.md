# shadPS4 handoff adaptation and U1 mapping-cache optimization

## Gun-material handoff finding

Committed own shadPS4 `204054e9c` uses ordered GPU-write preservation followed
by buffer retirement at save/cinematic boundaries. Later `e4e388051` changes the
default to retire only CPU-authoritative buffer/image identities; it preserves
GPU-written scene data and avoids broad readback into incoming save memory.

Native's current handoff retired CPU-authoritative images, but did not refresh
the CPU-owned contents of persistent sparse buffer arenas. The equivalent is
not deleting those whole arenas (which contain persistent GPU data too).

New U2/U3 transition-only `RefreshCpuOwnedForHandoff`:

- Runs after draw-pipe drain and the existing scheduler completion fence.
- Preserves whole pages overlapping precise GPU-written byte ranges, GPU-dirty
  tracker ranges, unresolved CPU/GPU shadows and GPU-owned/dirty image aliases.
- Marks only remaining resident CPU-owned ranges as CPU-modified, so subsequent
  binds upload current guest data instead of keeping an old clean buffer view.
- Does not read old GPU bytes into guest memory, clear dirty ownership, destroy
  arenas, delete saves/caches or add a per-frame completion fence.
- Used by existing U2/U3 save/movie/decoder transition hooks, not U1. These hooks
  are not a universal in-engine death/cinematic notification API.
- `UNCHARTED_HANDOFF_CPU_REFRESH=0` disables this new choice for isolated A/B.

This adapts a missing mechanism, NOT a confirmed visual fix. The U3 capture has
populated bound material constants; neither GPU texture bytes nor candidate
vertex bytes have yet been downloaded to identify the final black-gun cause.
The older broad GPU-readback protocol was not copied speculatively.

## U1 FPS work

Live U1 measurements: roughly 25 FPS, ~40% stage-A waiting at DispatchDirect,
~3.6 ms/frame total mapping checks, ~0.12 ms/frame material copies, zero warmed
shader compilation. Upstream has the same dispatch drain. Removing it without
the coherent guest-memory copy path would risk the previous regressions.

The thread-local mapping cache previously linearly scanned eight recent regions
and replaced them round-robin. It now uses 64 sets / two ways with two bounded
probes per lookup, indexed by query address. Both clamp and region queries share
the existing generation-stamped entries. VMA-table writes still invalidate all
old-generation entries, reserved mappings still fail, and queries crossing a
cached mapping boundary still take the original locked walk. No mapping guards
or synchronization fences are removed. The cache-disable diagnostic remains.

This reduces lookup/cache-thrashing opportunities; no measured FPS gain or
stable 60 FPS claim is justified yet. Native execution still has host rendering,
translation and synchronization costs. Larger GPU-owned copy/synchronization
changes need controlled tests, not a native-is-free assumption.

## Checks

Runtime build passed. Tests passed:

- Actual runtime mapping code: 64-map working set, generation invalidation,
  reserved entries, adjacent mappings, holes, bounds/backing aliases and bypass.
- Handoff range policy: page rounding, tiny cross-page GPU writes, exclusions,
  clean ranges, empty/reversed ranges and shadow-style protected pages.
- Material copy, texture coherency and transition-cleanup policies.
- Actual material SPIR-V emitter; both generated modules validate for Vulkan 1.3.

Policy tests are not a live Vulkan ownership/visual test. Save/reload, natural
movie completion/skip, black guns and FPS remain to be verified in-game.
