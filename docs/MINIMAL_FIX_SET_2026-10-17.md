# Reduced fix set, 2026-10-17

This supersedes the experimental resource-handoff notes for the current build.
Source backup: `F:\Uncharted_Native_backups\before-experimental-removal-20261017`.

Retained: U3 exposure/brightness and pub material guards; U2/U3 depth-of-field
mask clearing; save/movie transition buffer handoffs; launcher and save/load/
overwrite UI and persistence. The confirmed shader-permutation ownership crash
fix remains. Existing user saves and settings are not removed.

Removed: custom character/influence/cloth clamps, extra U1/U2 result readback
policies, per-frame scalar-copy synchronization additions, pacing changes,
GC throttling, worker spin backoff, descriptor recovery for U2 weapon shaders,
and experimental resource-handoff tests. Diagnostic launchers are not packaged.

Shader caches use a new `-minimal-001` namespace. Old caches remain untouched;
first-use shader compilation is expected. This is not a claim that floating,
cloth, FPS, or all title-specific crashes have been fixed.

Follow-up: the supplied U1 assertion log required targeted resource-table and
format crash handling; see `U1_RESOURCE_CRASH_2026-10-17.md`. Only the documented
arithmetic, fault-recovery and metadata-version corrections were restored, not
the broader removed experiments.
