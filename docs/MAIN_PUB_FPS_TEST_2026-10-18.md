# Main-build pub-guard removal for FPS testing — 18 October 2026

Target: F:/Uncharted_Native
Output: dist/uncharted-windows
User redirected this test from the separate F:/New folder (2) build.
No brightness-only Test B was applied to that separate build.

## Reason

The user reports FPS high in all games with the three suspect groups off in the
separate build, then a drop after the pub-only Test A. The user requested removal
of that group in the MAIN build for testing.

Main is not identical to the separate branch: it did not contain the 64-byte
shadow merge. Its existing upstream byte merge remains untouched.
This test removes the matching U3-specific shader/material guards actually found
in main, rather than copying another branch's whole renderer.

## Changed (five existing source files)

- vk_pipeline_cache.cpp: remove special first-compilation/permutation and writable
  output handling for 7fdd6f1e; restore normal GetProgram path.
- specialization.h: remove that shader's presence-bitset equality override and
  pub-only ResourceMask64/HasAllWritableResources helpers.
- lower_buffer_format_to_raw.cpp: remove the U3/hash-specific reserved-descriptor
  rewrite. Generic IsUsableBufferFormat/null-format safety remains.
- shader_info_collection_pass.cpp: remove automatic per-shader DMA exception for
  U3 c6ee45bb. The generic EmitReadConst uses_dma correction remains intact.
- vk_pipeline_serialization.cpp: ordinary binary compatibility version changes
  only for U3 (2026101802) so cached removed shader behavior cannot survive the test.
  Other titles retain version 11; metadata remains version 8.

Generic vector-size/validity checks and cache-owned specialization pointers remain.
These protect other titles and are not U3-scoped pub behavior.

## Unchanged

U3 brightness/exposure shaders and tracking, VideoOut/presenter gamma, blue-texture
coherency, save/cinematic handling, material-copy candidate, DOF removal, UI,
configuration, source of the buffer byte-merge path and all unrelated dirty edits.
No shader cache or game save was deleted.

The main worktree had pre-existing changes, which were preserved. The build uses
that existing source state; this report does not claim a binary equivalence test
against every older distributed main package.

## Backup

F:/Uncharted_Native_backups/before-remove-pub-fps-test-20261018

Contains prior installed runtime, tracked-source diff and exact before-edit copies
of the five source files. Prior installed main runtime SHA256:
E9BC56E21BE5CCBE3FC9D39EA5F42C5CF2B76213DE0C7CBDE57813DF58BF77BF

The separate Test A runtime remains:
77A7D0AC18E0C219AADEDB82FE394E90B49E1D55FB08B0D121E1D4D9992A4055

## Checks and required test

Runtime build passed; nine checks passed: resource-validation, texture-coherency,
pipeline-ownership, real material SPIR-V emitter, material-copy policy, handoff
ranges, transition cleanup, movie-session lifecycle and SRT crash regression.
Whitespace checks passed. These do not establish FPS recovery or pub stability.

Use the main package, same save/camera/settings and one running game only.
U3 may compile its changed shaders once; compare steady FPS after this settles.
Check pub stability separately. The user must confirm FPS before further changes.
