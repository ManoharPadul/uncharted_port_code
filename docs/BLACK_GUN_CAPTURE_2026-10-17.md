# U3 black-gun diagnostic capture

First capture: `dist/uncharted-windows/user/black-gun-diagnostics/frame_1792203633.txt`
(6,306,658 bytes; 144 passes; 1,451 recorded DRAW headers). User confirmed the
affected scene was visible before the capture trigger was created. No desktop
controls were used. Runtime log is in the configured user directory at
`C:\Users\Mindro\AppData\Roaming\shadPS4\last_run.log` for this run.

Observed candidate: 1167-index mesh, VS `b20635d6`, PS `e23c9e31`, also using
VS `d701fef2`/PS `3031e8c2` in another pass. It binds BC1/BC5 material textures
including `0x115f954000`, `0x115f980000`, `0x115f9d8000`, `0x115f9e4000` in this
process. This is a plausible weapon draw, not a confirmed identification. These
addresses are per-run allocations, **not patch targets**.

The latest U3 log shows successful `Material constant coherency` operations, but
the user still sees black guns. Do not claim the small-copy patch resolved it.

The capture contains no ordinary buffer records for PS `e23c9e31`. Inspection
found that `BindBuffers` did not trace its constant-ring branch at all. Thus the
missing records do not prove missing bindings or zero material constants. Several
vertex buffers show zero CPU backing, but GPU-produced vertex data need not be
mirrored there; those zeros do not prove bad GPU geometry either.

Follow-up diagnostic change: record the actual bound constant-ring snapshot,
with its original guest-source address as metadata, plus raw hex words alongside
floats in detailed mode. It does not re-read guest memory or trigger GPU readbacks
to inspect those bindings, and introduces no rendering/material workaround.

The first capture proves only that these resources are bound, not whether the
GPU texture contents, constants, depth tests or final output are correct. The
next step is the same aimed scene with the constant-ring-inclusive capture. Keep
the existing render/texture/cleanup changes for that comparison.

Follow-up: own shadPS4 shader dumps for the candidate programs exist under the
configured user's `shader/dumps`, dated September 2026. Their nested flattened
SRT data extends beyond 256 bytes. Detailed capture now records up to 4 KiB for
the four candidate stage hashes while keeping other stages at 256 bytes; both
CPU backing snapshots and bound-ring snapshots remain explicitly labelled.
This diagnostic-only extension does not change shader execution or imply these
meshes have been definitively identified as guns.

## Second capture: populated actual bound constants

`frame_1792217041.txt` (28,634,878 bytes, 144 passes) was captured after the user
confirmed readiness. Runtime identity was U3 big3 / CUSA02320 / 1.02.
The candidate pair `b20635d6` / `e23c9e31` draws a 690-index mesh in this scene
and binds a 1,872-byte flattened constant-ring block with populated descriptors,
lighting/transform scalars and nonzero float data. The accompanying
`3031e8c2` pass binds a populated 164-byte block. This disproves the blanket
claim that the candidate shader has no constants; it does not prove every
constant is correct or that the GPU texture contents are valid.

The scene binds BC1/BC4/BC5 textures at per-run addresses including
`0x115c1ac000`, `0x115bb88000`, `0x115c1d8000`, `0x115c388000`, `0x115c394000`.
The vertex stream's CPU backing is zero, but it is GPU-generated and has NOT
been downloaded; CPU zeros cannot establish that GPU normals/UVs are zero.
No colour shader override or forced CPU upload is justified by that observation.

U3 log windows around the capture showed 60 FPS with warmed pipelines; the
capture itself produced a transient long frame and is excluded from performance
conclusions. The user then switched to U1 for a separate low-FPS check. A bounded
GPU-only texture/vertex readback capture remains the next diagnostic step, with
no publication back into guest memory; it has not yet been implemented/run.
