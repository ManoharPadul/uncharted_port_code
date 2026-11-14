# All-gun rendering and crowd observations

User clarification: ALL guns are black, not one pistol. No per-weapon texture
replacement or guessed shader-colour substitution is an adequate fix.

## Correcting the earlier shader hypothesis

GPU snapshots from session 1792310270283555 decode to character hair/eyebrow
atlases. The 690-index b20635d6/e23c9e31 and d701fef2/3031e8c2 draws therefore
were not established weapon draws. Their nonblack images and populated constants
do not prove the actual weapon material works. Previews and statistics are in
out/gpu-texture-review-20261018; original snapshots are preserved in the package's
user/gpu-resource-diagnostics directory.

The decompiled c6ee45bb cache entry produces interpolated geometric attributes
and a distance encoding; it samples no texture. Its old material-DMA exception
is not evidence that it controls the gun's colour. It remains unchanged here.

Read-only bounded sampling compared 244 texture addresses already recorded in the
frame with 26 local weapon packs (no process writes/suspension). Four nontrivial
8-byte compressed-block matches associate 0x115b110000 with colt-defender-pistol.pak.
This is a stronger asset lead, not yet a full texture-identity proof. Its draw is
2892 indices, VS 018df405 / PS b0c866cd, pass 19. The material also samples colour
at 0x115b0e4000, reflection at 0x115b13c000 and shared screen-lighting resources.
The offline samples did NOT retrieve these images' GPU contents.

Full bounded constant logging now includes that shader pair. The runtime rebuild
contains diagnostic changes only since the preceding installed runtime.

## Crowd baseline, SRT disabled

The user reports Nathan and NPCs disappearing/reappearing. The crowd capture is
frame_1792310846.txt. Its baseline log is preserved at
out/srt-recovery-20261018/u3-crowd-blinking-baseline.log.

Measured intervals: 31.4-35.5 FPS; median frame time around 33.1-33.3 ms;
p99 around 50.4-50.8 ms; zero new shader/pipeline compilations. About 1800-2170
draws/frame, 47-49 thousand mapping checks/frame; mapping time overlaps other
timings and is not additive. Buffer binding about 11 ms/frame; material-copy
wall time 2.4-5.2 ms/frame; host-copy waits about 9-10% of the interval.
These are CPU/ordering/copy-path leads, not proof that rendering or one feature
alone causes the entire gap. No 60-FPS crowd fix has been measured.

The actual run reports GPU readbacks Off (0), CPU idle-worker backoff active.
With readbacks Off, MemoryTracker::InvalidateRegion bypasses GPU-page resolution
and marks CPU state directly; the GPU-preserving shadow/merge callback does not
run. That is a concrete behavioral difference from Relaxed, relevant to shared
character/weapon allocations, but must be tested rather than declared causal.

Next controlled comparison: Relaxed readbacks (1), SRT OFF, same saved settings,
CPU backoff unchanged. Do not force Precise/global DMA or disable blue-texture
corrections. Saved preferences and save files must remain unchanged.

## Relaxed comparison started

After the user closed the session, the diagnostic-only capture update was installed:
runtime SHA256 431679F297A50B526DFC6AF5E46431BB983ED39B866BDAD8C6AC099117B8D981.
The saved launcher environment was constructed in memory, then the one-run
UNCHARTED_READBACKS=1 override was applied AFTER the saved readbacks=0 selection.
The packaged Uncharted.exe --run was launched with SRT=0 and the same remaining
settings. The live log confirms `GPU readbacks: Relaxed (1)` and worker backoff
active. This avoids an environment override being silently masked by --play's
saved profile. No persistent preference was edited.

Unchanged hashes before/after launch:
- settings.json D77E66E396DAA9E7334FCFB5CF15AC0EE6B8DB6BFA6283D1BC3E84E1D75FFE30
- uncharted.ini A1DC1B0A25BCDB2A6E08BA158BE60C9EEC86370109B4C1C183FB67A8985DE961
- input.ini A55B3B5938E4882961F0D7C05F720F893F72E200CAE03CBEA0CA548ADD6F4D4A

GPU-byte capture now targets 018df405/b0c866cd, the pack-associated weapon lead.
The user still needs to load the same crowd scene and report blinking/guns/FPS;
no outcome or performance gain is asserted yet.
