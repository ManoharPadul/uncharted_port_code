# Weapon colour capture and bounded A/B

## Verified session

The launched main-package process is U3 (`big3-ps4_Shipping.elf`, CUSA02343
01.02), even though the user mentioned U2 in their ready reply. Runtime before
this A/B is SHA256 0FF6250259E3AAD95FEB8F66C8B3B1A54830AFD28BDF621543C0C20918F77A68.
Relaxed readbacks=1, SRT sync=0, CPU backoff unchanged. The added backing-write
queue and expanded mip-hash blue correction remain removed. Generic exact-copy
image alias invalidations remain; those are not the removed queue/hash group.

Capture: `dist/uncharted-windows/user/gpu-resource-diagnostics/frame_1792312804.txt`.
GPU snapshot session 1792312804027110. Offline preview/summary:
`out/weapon-gpu-review-20261018/contact.png` and `summary.json`.

VS 018df405 / PS b0c866cd / 2892 indices samples a recognisable pistol atlas.
Actual GPU colour 0x1161290000 (BC1 sRGB, 512 squared) contains valid metal/grip
detail, mean RGB about 78/76/73 and 0.028% near-black pixels. GPU surface data
0x11612bc000 is also populated. This establishes that those two GPU images are
not empty/solid-black in this draw. It does not prove UVs, other lighting images,
all guns, other chapters or U2 are correct.

The captured 208-word fragment flat buffer has 0xffc00000 NaNs at words 86..88.
The own-shadPS4 cached b0c866cd SPIR-V, decoded with spirv-cross, reads these
words as an additive RGB contribution before the final output clamps. This is
a concrete shader-input lead. The cached binary predates this run; matching the
exact current native output and finding the producer are still required.

## A/B only, not a confirmed production fix

`UNCHARTED_WEAPON_FINITE_LIGHT_TEST=1` enables a narrowly bounded workaround:
U3 fragment shader b0c866cd, exactly 208 words, only when words 86..88 contain
NaN or infinity. Suppress that complete additive contribution by uploading a
private constant copy with those three words zero. All other words, GPU image
contents, guest memory, prepared constant rings and shader binaries are unchanged.
Finite inputs are untouched. No GPU readback or queue wait is added.

The option is OFF by default. This is a diagnostic workaround, not recovery of
the original missing light, and is not yet extended to U2 or other hash/layouts.
An in-game comparison must establish whether the pistol gains its textures and
whether the contribution needs restoration from its actual producer instead.

The native runtime and `weapon-light-test` built successfully. The executable
scope tests and four blue-rollback/handoff checks pass. Installed closed into
the main package, SHA256
701170C81F7C5426356F8F5B523DC4AB8AED3532908B60D3FAD5D740359E60C0.
Prior runtime and live baseline log preserved in `out/weapon-light-ab-20261018`.
U3 started with the explicit one-run test flag, Relaxed=1 and SRT=0; saved launcher
preferences unchanged. User verification is pending, not a verified gun repair.

## User result: blue, not fixed

The user reports the gun changed from black to blue. The live log confirms the
finite-colour test ran for b0c866cd. Capture frame_1792313375/session
1792313375215277 was saved while the blue result was visible. Its pistol colour
and surface GPU snapshots have exactly the same decoded statistics as before
despite different guest allocation addresses. Neither cache eviction nor missing
weapon files is an adequate explanation for this particular captured draw.

The workaround is incomplete and must NOT become the default or be claimed as
original colour restoration. The next one-run test disables it and enables only
the fragment b0c866cd SRT consumer through UNCHARTED_WEAPON_TABLE_SYNC_TEST=1,
with UNCHARTED_SRT_SYNC=1 as its separate explicit prerequisite. All other
shader hashes/stages return before plan decoding, dependency checks or downloads.
This isolates the material-table visibility hypothesis without re-enabling the
known failing skinning/cloth consumers. Global shared range tracking still has
some diagnostic overhead; no no-cost-performance claim is made.

## FPS evidence

The current live interval before the A/B reported 47.2 FPS, 1555 draws/frame,
zero shader/pipeline compiles, material-copy wall 0.736 ms/frame, buffer binding
6.895 ms/frame, mapping checks 9.092 ms/frame (overlaps other timings), host-copy
wait 14.3%. That is not a controlled same-scene comparison proving which change
caused a regression. The bounded capture itself deliberately stalls the GPU and
must be excluded from any FPS comparison. No stable-60-FPS claim is justified.

## Own-shadPS4 audit

Save/movie hook presence is confirmed in the running native log. Re-copying the
same hooks cannot be called a new gun fix. The own release additionally orders
buffer/image invalidation on the GPU thread and preserves tracked image data
before CPU write faults (not after decoded CPU writes). Native currently watches
only the exposure-sized image for that path; its old generic image download does
not preserve tiled/compressed/mip layouts like the own release batch/tiler path.
Do not broaden image readback to weapon textures using that old linear function.
Those differences need separate layout/order tests, not an unverified blanket
cache reset or re-enabling the previously crashing broad SRT candidate.
