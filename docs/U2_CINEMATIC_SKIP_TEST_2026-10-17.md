# U2 cinematic-skip crash: isolated test

Follow-up: the shared texture fix now uses ownership-preserving transition handling,
not the original broad buffer readback described below. See
`SHARED_TEXTURE_FIXES_2026-10-17.md`. The decoder-end test remains opt-in.

The supplied current-build log ends in the guest's `GetSubMeshInstance` assertion
(`iSubMesh < m_numSubMeshInstances`, offset `0xc47e31`, executable SHA256
`5047b693b1c6fd06ccb1eacecacee60b6183bedc18d023cac276e1ec6009dfe2`).
The user confirms pressing Skip triggers the crash. The underlying corruption
has not yet been proven or fixed by an in-game reproduction.

The existing movie handoff only recognizes an exact arena unmap. This test adds
an alternate boundary when a decoder that produced pictures is reset/deleted.
It drains submitted GPU work, publishes modified buffer ranges using the existing
handoff mechanism, and resets graphics/compute bindings before returning to the
guest. It does not bypass the assertion or alter mesh indices.

This path is **opt-in** using `UNCHARTED_MOVIE_END_HANDOFF=1` (or the inherited
`BB_MOVIE_END_HANDOFF=1`). `Test-Cinematic-Skip.cmd` launches the packaged launcher
with that variable; close existing launcher/game processes first. Normal launches
retain existing behavior pending validation. U1 is excluded; U2/U3 are selected by
the existing executable/title selectors.

Expect a warning-level `Uncharted movie-end handoff (decoder reset/delete)` line
when a live session ends. Previous handoff messages were info-level, hidden by
the default warning filter: their absence was not proof of a missing handoff.

`movie-session-test` checks unused decoder deletion, invalid/delayed pictures,
multiple frames, reset followed by deletion, and decoder reuse. It does not test
real Vulkan synchronization or establish that the crash is resolved. No GPU waits
were added per gameplay frame; transition latency/FPS still need measurement.

Verification: load the same U2 save, reach the same cinematic, press Skip. Report
whether gameplay resumes, freezes, or crashes and provide the complete new log.
Keep the normal run as the comparison. Do not clear caches or modify game files.
