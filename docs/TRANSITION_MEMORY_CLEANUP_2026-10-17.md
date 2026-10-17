# Transition-time memory cleanup

Enabled by default in the shared U1/U2/U3 renderer, including supported standalone
and Collection selectors. This supplements SHARED_TEXTURE_FIXES_2026-10-17.md.

## Hooks actually installed

- Existing save-data handoff when an existing slot mounts, including observed save
  loads. This also runs on existing writable mounts, as before.
- Videodec2 decoder creation, after argument-size validation and before allocating
  the decoder: an explicit cinematic-start boundary, not every decoded frame.
- The previously recognized movie-arena unmap.
- Decoder reset/delete **only when the existing cinematic-end test is opted in**.

There is no verified universal guest death/checkpoint-restart event in this runtime.
A restart which reloads a save through the mount hook gets cleanup; a restart
entirely within game memory does not necessarily do so. Do not label this as
cleanup after every death. In-engine cinematics which never use Videodec2 also do
not have a new start hook. Identifying those transitions requires a separate
game/version-matched signal, not guesses from arbitrary file opens or frame count.

## What cleanup does

1. Drain draw recording and complete the existing GPU transition boundary.
2. Reset attachment/binding identities and retire CPU-authoritative textures;
   preserve GPU-owned images, sparse buffer arenas, dirty ranges and CPU shadows.
3. If image retirements queued destruction on a new scheduler tick, complete that
   tick and process deferred deletion. Previously logical retirement could leave
   those allocations pending into the new scene.
4. Trim older completed staging buffers. Never free held CPU readbacks, incomplete
   GPU allocations, or current-frame allocations. Retain up to eight prewarmed
   16 MiB upload blocks (128 MiB), and up to one block in other rings, subject to
   the existing user-configured keep limit. Larger unheld idle dedicated staging
   allocations can be freed as well. Active allocations may keep usage above this.

The log reports retired CPU-backed image count and released staging allocation
count/MiB. These are allocation counters, not an exact measurement of physical
VRAM or process working-set change. Host-visible buffers may reside in RAM or
VRAM depending on device memory type. Freed allocator memory need not immediately
disappear from driver/OS monitoring counters.

Compiled shaders/pipelines and on-disk cache files are untouched. No saves or
settings are deleted. No per-frame Finish/wait or periodic whole-cache flush was
added. Cleanup adds bounded work at transitions and may lengthen a load or cause
later reallocation; stable FPS/no hitch is not proven by compilation.

Set `UNCHARTED_TRANSITION_CLEANUP=0` (legacy alias `BB_TRANSITION_CLEANUP=0`) for
an A/B run: disables the new cinematic-start cleanup, immediate retirement drain
and staging trim. The previously installed ownership-preserving save/movie
handoff remains; this is not a global rollback of the shared texture fixes.

## Verification and limitations

- Build succeeds; transition-cleanup policy, texture coherency, movie lifecycle,
  pipeline ownership, descriptor validation and real SRT fault/retry tests pass.
- Policy tests cover held, incomplete, current-frame, future-frame and startup
  allocations, and release of completed older allocations. They do not create a
  Vulkan device or reproduce game transitions.
- Test the same death/checkpoint reload, save switch, and cinematic startup and
  inspect the new `Uncharted transition cleanup` lines. Compare memory before and
  after and report any black textures, freeze or subsequent stutter.
- Live memory cannot safely be discarded merely to lower counters. The separate
  VRAM-budget/backing-allocation policy issue from message (8).txt remains open;
  this does not guarantee 4 GB/8 GB operation or resolve every OOM.

Backup: `F:\Uncharted_Native_backups\before-transition-cleanup-20261017`.
