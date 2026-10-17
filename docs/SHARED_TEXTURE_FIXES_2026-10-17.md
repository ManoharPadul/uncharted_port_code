# Shared Uncharted texture coherency fixes

Applied to `F:\Uncharted_Native` after the repository sweep. These are shared
renderer fixes, not replacements for the game's assets or shader-colour overrides.
UI, DOF removal, user data and settings remain unchanged.

## Applied

- Backing-memory write notification and locked texture invalidation, adapted from
  spacepepperoni `19e6c5f` (original GOW3 fix `a101edbf`). Pending writes prevent the
  clean-image fast path until invalidations have been processed. GPU-modified
  images retain their authoritative contents. Fence/label-sized writes are excluded
  as in the reference, to avoid adding invalidation traffic on every signal.
- Matching full guest-image hash ranges in MarkAsMaybeDirty/RefreshImage, and
  per-mip upload baselines, from spacepepperoni `4f5a95a`. Included its follow-up
  `e0baa3b`: hash small images and potential GPU-written targets/storage, not every
  large read-only streamed mip. No shader-cache version bump is necessary: this
  changes runtime image ownership, not compiled shader semantics.
- Independent mip/layer containment and stencil-compatible association from
  Pepin208 `1d02741` (shadPS4 #4818/#5118). More mip levels cannot compensate for
  missing array layers, and an unrelated colour surface cannot become stencil
  simply because its guest address matches.
- Ownership-preserving scene-boundary adaptation of ManoharPadul/ShadPS4_Code
  `e4e388051`: complete submitted work at the existing boundary, reset bindings,
  invalidate begin-render/attachment identities, and retire only CPU-authoritative
  textures. Keep GPU images and authoritative buffer ranges/CPU-write shadows.
  Removed the old helper which read back then force-uploaded every modified range.
  CPU buffer writes continue to be uploaded through the normal dirty tracker.
  Native uses persistent sparse arenas, so it does not copy the other renderer's
  discrete-buffer retirement or prediction machinery.
- Matching GPU-image GC ownership guard from that committed shadPS4 change: do
  not evict GPU-modified data without a supported pressured linear readback.
  Existing thresholds unchanged. This can retain more necessary GPU state;
  low-VRAM pressure still needs monitoring and the separate VRAM-policy audit.

References:

- https://github.com/spacepepperoni/uncharted_Linux/commit/19e6c5f7c4c928fbe349415d8e7335dbc58b98a6
- https://github.com/spacepepperoni/uncharted_Linux/commit/4f5a95a2e383d6ce09483ef4ffc33b212fcde50a
- https://github.com/spacepepperoni/uncharted_Linux/commit/e0baa3b2a506655d89b259f118e9682286ec61dc
- https://github.com/Pepin208/uncharted_pc_linux/commit/1d027419b0725e13148b2b666a3edcdc6eecface
- https://github.com/ManoharPadul/ShadPS4_Code/commit/e4e388051e21938c531d85db0eaa7c553a95d838

## Coverage

Texture coherency/format fixes are in shared code for U1/U2/U3, standalone and
Collection. Save and recognized movie-arena handoffs now also include the existing
U1 selector. Selectors recognize CUSA02320/02343/02344 Collections and standalone
CUSA03280/03281/03282. Decoder-end synchronization remains opt-in through
Test-Cinematic-Skip.cmd until the cinematic Skip reproduction is validated; it
now uses the same ownership-preserving helper. No per-frame GPU wait was added.

This is not a complete import of the experimental readback, floating, pacing,
PS5, VRAM or performance bundles listed in the earlier audit. No blanket texture
deletion on arbitrary file opens/menu events was added. Normal unmap semantics
still remove resources within an actually released guest range.

## Verification

- `texture-coherency-test`: independent mip/layer containment; changed tail bytes;
  GPU versus CPU ownership and upload decisions; GPU-image eviction policy;
  selective hashing to avoid large streamed-texture overhead.
- `pipeline-ownership-test`: prior cache/sampler regressions plus compatible and
  incompatible standalone stencil-plane formats.
- `resource-validation-test`, `srt-crash-test`, `movie-session-test`: pass.
- Runtime builds successfully. These CPU tests do not exercise real Vulkan cache
  invalidation, all title variants, or prove the screenshot's corruption fixed.

Retest U2: fresh start -> affected chapter -> another save/chapter -> return to
the original chapter/menu. Check statue/material colours, guns, then death/reload
and cinematic Skip separately. Compare FPS in the same spot and retain the log.
Also check U1 blue textures and U3 bathroom materials in their affected areas.
Stable FPS and universal crash resolution are not established by compilation.

Source and previous main runtime backup:
`F:\Uncharted_Native_backups\before-shared-texture-fixes-20261017`.
The shadPS4 worktree's unresolved merge files were not copied or modified.
