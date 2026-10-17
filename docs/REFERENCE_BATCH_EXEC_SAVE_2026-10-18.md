# Reference integration: EXEC lane semantics and centered save UI

This is a partial, testable integration, **not all outstanding reference fixes**.
Target `F:\Uncharted_Native`; do not change `F:\New folder (2)`.

## Added

- Save/load list bounds and centering copied exactly from New folder (2)'s
  `gpu/shim/bbport_overlay.cpp`. That file now matches. Overwrite confirmation,
  controller navigation, selected-game `sce_sys/pic0.png` and persistence remain.
- Reference `2ed0d8f` EXEC-aware `V_READFIRSTLANE_B32`: pass the guest EXEC
  predicate through translation and IR, ballot it, select its first enabled lane,
  and shuffle the value from that lane. Handle an empty ballot without using
  the undefined find-LSB result as a shuffle index. Declare both ballot and
  shuffle capabilities. Existing CPU SRT offset handling still accepts only
  uniform operand-zero offsets and leaves varying cases unresolved.
- Shader binary cache versions: U3 `2026101803`, other titles `12`. Metadata
  remains `8`; pipeline keys `5`. This rejects old generated BroadcastFirst
  code without deleting caches. Initial shader compilation may recur.

Reference implementation:
https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/blob/2ed0d8f150f7799b1ce10444cdb7af35b53ce6de/gow3_pc/gpu/shadps4/shader_recompiler/backend/spirv/emit_spirv_warp.cpp

## Black-gun status and exclusions

Lane selection can change scalarized shader addresses/values, but no capture
establishes it as this user's black-gun cause. Do not describe this as a proven
gun-texture fix. The previous captures showed populated bound constants; no
black-to-colour material replacement or blanket texture upload was added.

Pub-specific descriptor/output/permutation guards, 64-byte merge and
`c6ee45bb` forced material-DMA exception remain absent. Keep the user-confirmed
resolution-independent DOF removal, including correct recorder snapshots and
submitted clear barriers. Other fixes and user settings/saves are preserved.

Still outstanding: coordinated protected EOP readbacks and recorder/flip ordering,
U2 GPU-only copy64 with its result handoff, readback pruning, backing-cache fast
paths, full guest-resolution port and the gun-resource diagnosis. Do not enable
the reference's individual GPU-only/async switches without those dependencies,
or claim its FPS/crash-free results for this build. See MAIN_FIX_AUDIT_2026-10-18.md.

## Verification

`exec-lane-shader-test` exercises actual guest translation, IR and capability
collection, then emits wave32/wave64 profiles with empty and masked EXEC input.
All four modules pass `spirv-val --target-env vulkan1.3`. This is code-generation
validation, not a numerical GPU execution or visual test.

The initial test assertion popup was a fixture error: `post_order_blocks` was
empty, so collection visited no instructions. Explicit decoded register fields
and the correct instruction category are now supplied. Windows test assertions
are redirected to stderr; no production assertions were disabled.

Before publishing a claim: test U2/U3 black guns, save/cinematic return, death/
reload and warmed FPS against the same save/camera/settings. Shader compilation
after version changes is not steady-state FPS. Regressions need isolated tests.

Source diff and prior runtime backup:
`F:\Uncharted_Native_backups\before-reference-batch-20261018`.
