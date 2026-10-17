# Own shadPS4 black-material audit

Compared committed shadPS4 `204054e9c` and `e4e388051` with the current native
working tree. The local shadPS4 integration worktree contains unresolved merges;
its live files are not a safe wholesale port source.

## Concrete findings

1. In shadPS4 `shader_info_collection_pass.cpp`, U3 fragment shader `c6ee45bb`
   is permitted live GPU SRT reads even when global DMA is off. Its
   `emit_spirv_context_get_set.cpp::EmitReadConst` honours the same exception.
   Native shader analysis has that exception, but native `EmitReadConst` only
   checks `IsDirectMemoryAccessEnabled()`. This is a concrete analysis/emitter
   inconsistency: with the default global setting off, the emitter selects flat
   data even for this specially enabled shader. It is a material-path lead, NOT
   proof that this shader draws the black gun.
2. The same shadPS4 source explicitly keeps U2 weapon shaders on CPU-flattened
   SRT reads rather than enabling DMA for every shader. Do not enable global DMA
   as a supposed universal gun fix.
3. shadPS4 write invalidation preserves tracked GPU images before invalidating
   them and orders buffer/image operations together on the GPU command thread.
   Its comments specifically describe streamed vehicle/weapon material aliases
   becoming zero-filled when this is split or omitted. Native ordinary reads
   call both caches, but native write invalidation calls buffer invalidation
   followed by image invalidation without this explicit tracked-image readback.
   Native buffer invalidation also has asynchronous shadow/merge behavior absent
   from the old simple protocol. A safe adaptation must respect those owners;
   adding unconditional readbacks could overwrite newer CPU data or hurt FPS.
4. Older shadPS4 save handoffs explicitly identify stale buffer generations as
   a cause of black weapons. Later commit `e4e388051` replaces broad retirement
   with CPU-authoritative-only retirement to preserve persistent GPU data.
   Those are different historical policies, not two fixes to blindly stack.
   Native uses persistent sparse arenas, not the same discrete buffer identities.
5. Compute shader `2d215c3b` is a small contiguous copy producer, not a gun-colour
   fragment shader. Its HLE is opt-in in the inspected shadPS4 commit. Native's
   small-copy candidate runs successfully but failed the user's visual test;
   it is not a confirmed gun fix.

## Capture and test limits

The first native capture identifies a plausible 1167-index mesh with VS
`b20635d6` / PS `e23c9e31` (also another pass `d701fef2` / `3031e8c2`). These
are candidates, not proven gun identities. No matching targeted replacement was
found in the inspected own-shadPS4 source. CPU zeros in GPU-written vertex data
do not establish that GPU contents are zero.

The user now reports black textures even after starting a new game. Therefore
save selection alone cannot explain the fault; movie startup and ordinary
resource binding/coherency remain relevant. The constant-ring-inclusive second
capture has not yet been triggered. The running diagnostic game was left intact.

## Follow-up implementation

At the user's request to close/update, `EmitReadConst` now follows
`ctx.info.uses_dma`, the same analysed decision used to create its BDA resources
and dynamic-read helper. The existing bounded ReadConstWindow path is unchanged;
ordinary U2 shaders remain flattened when DMA is off. This does not introduce
global DMA or a guessed weapon colour replacement.

Shader binary version advanced from 10 to 11 so old compiled code is rejected
and regenerated. No save/configuration files or shader-cache directories were
deleted. A one-time recompilation cost is possible.

`material-srt-shader-test` exercises the real SPIR-V emitter with global DMA off:
the per-shader-enabled program calls `read_const_dynamic` exactly once, while
the ordinary flat program has no such helper/call. Both generated modules pass
`spirv-val --target-env vulkan1.3`. Material-copy, texture-coherency and
transition-cleanup policy tests also pass. These checks establish code-generation
correctness for the synthetic cases, not a visual gun fix or measured FPS gain.

The buffer/image write-alias mismatch remains an investigation lead, not an
implemented or confirmed fix. Neither game's black guns are confirmed fixed.
