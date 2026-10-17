# Restore separate U3 material reads; validate scalar-copy layouts

Main target: `F:\Uncharted_Native\dist\uncharted-windows`.
This is the next staged implementation, not completion of every outstanding port.

## Added

1. Restore the collateral material-read exception identified by the rollback audit:
   U3 fragment shader `c6ee45bb` may use its analysed live GPU constant reads when
   global DMA is off. No other shader or title is forced onto DMA. The existing
   `EmitReadConst` analysis/emitter consistency fix remains.
2. Adapt reference scalar-copy eligibility guards: CPU HLE accepts only linear,
   aligned, single-dword descriptors; source channel X must select X. Swizzled,
   thread-indexed, wrong-format/stride/type, multidimensional and incompatible
   64-wide workgroup layouts use the real GPU shader instead. This avoids
   substituting memcpy for different shader address/channel semantics. It does
   not turn U2 copy64 GPU-only globally or remove its existing result handoff.

Pub `7fdd6f1e` compile/permutation/output/descriptor guards and the separate
64-byte merge remain excluded. This intentionally restores the **separate
material exception**, not the entire group previously called the pub fix.

Working DOF, blue-texture protections, recent buffer/image-alias notifications,
centered save UI, save data, settings and other fixes are retained.

## Isolated U3 comparison

Default: material exception on.
`UNCHARTED_U3_MATERIAL_DMA=0` disables only the restored exception; legacy alias
`BB_U3_MATERIAL_DMA=0` is accepted. If both are set, the UNCHARTED name wins.
Do not enable global `BB_DIRECT_MEMORY_ACCESS` for this test.

U3 shader binary cache version is `2026101804` when enabled, `2026101803` when
disabled, so an off run cannot silently reuse an on shader or vice versa.
Other titles remain `12`; metadata `8`; pipeline keys `5`. No cache was deleted.
The first U3 run can compile changed shader entries; compare warmed FPS only.

This path can add synchronization work when the matching shader is used. No
zero-FPS-cost or visual gun-fix claim is made from compilation/policy tests.

## Checks

- Runtime build passes.
- Real shader-info collection: U3 Collection/standalone matching material enabled;
  off override, unrelated U3 shader, U2 and U1 remain on ordinary analysis with
  global DMA off. Synthetic ReadConst instructions supply the actual analysed
  requirements; no manual uses_dma assignment is used for this selection test.
- Existing real SPIR-V emission tests for dynamic versus flat material reads
  pass, and generated modules validate for Vulkan 1.3.
- Resource tests cover source swizzle, linear destination stores, descriptor
  addressing/layout, alignment and dispatch workgroup/dimensional fallbacks.
- Material-copy and texture-coherency regressions pass.
- No gameplay/visual gun/FPS confirmation yet. The earlier user reports both
  games' guns still black while blue-texture correction works.

## Outstanding work, not silently imported

Reference consumer-side GPU resource-table synchronization/general WriteThrough,
protected EOP result queues, recorder/flip ordering, readback pruning and CPU
backing-cache optimization still require coordinated integration. Enabling an
isolated GPU-only/async switch without its dependencies is not that port.
See FPS_REMOVAL_RECONCILIATION_2026-10-18.md for the full checklist.

Backup of prior source diff/runtime:
`F:\Uncharted_Native_backups\before-material-dma-scalar-guards-20261018`.
`F:\New folder (2)` is unchanged.
