# Black weapon materials: bounded coherency correction

## Latest test result

User reports black guns remain in U2/U3. The current U3 Chateau save log shows
`Material constant coherency` copies succeeding, so the path is active but not
sufficient. Do not describe the visual issue as fixed. A diagnostic launcher now
enables bounded per-draw shader/texture/constant binding capture for the affected
scene; CPU backing inspection deliberately avoids readback-triggering faults.

The user reports black guns returned in both U2 and U3 after the shared texture/
transition changes. No new reproduction log or frame capture has yet established
the exact shader/resources behind this regression. This patch is a targeted
candidate, not a verified visual fix or proof the latest cleanup caused the bug.

## Reference evidence

bc160201983 default HEAD remains `2ed0d8f`. Its `analysis/STATUS.md`, section
"FIXED 14 October 2026 (18:50): grey/black ground, unlit Nate", describes GPU copy
shader `2d215c3b` writing material/lighting constants while the CPU's SRT walker
sees stale guest memory. Later code uses coherent `BufferCache::WriteThrough`
for CPU-sourced copies and on-demand SRT synchronization for GPU-written tables.

- https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/blob/2ed0d8f150f7799b1ce10444cdb7af35b53ce6de/analysis/STATUS.md
- https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/blob/2ed0d8f150f7799b1ce10444cdb7af35b53ce6de/gow3_pc/gpu/shadps4/video_core/renderer_vulkan/vk_shader_hle.cpp
- https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port/blob/2ed0d8f150f7799b1ce10444cdb7af35b53ce6de/gow3_pc/gpu/shadps4/video_core/buffer_cache/buffer_cache.cpp

This is evidence for a material coherency failure family, not an upstream claim
that this exact user's black gun regression was reproduced there.

## Adaptation in this build

- Only `2d215c3b`, one-dword-per-group, 1D dispatches with nonempty aligned
  results up to **4096 bytes** take the new path. Both source and destination
  must be GPU-mapped. Existing larger/depth and U2 64-wide copies are unchanged.
- If the source is GPU-written, read back only its requested byte interval, not
  the ordinary 512 KiB window. Refuse the new path when the source page has an
  unresolved CPU/GPU shadow; use the real GPU shader instead.
- Read the synchronized source through the runtime's locked physical backing
  view, avoiding recursive read-watch faults. Take a snapshot for overlap safety.
- Complete earlier host copies and synchronize destination state **before**
  writing the new value. Write guest RAM, then record a staging-to-GPU copy in
  stream order. Remove authoritative GPU dirty ranges only for those replaced
  bytes; preserve neighbouring GPU-owned data.
- Log the first few successful copies or ownership-refused fallbacks as
  `Material constant coherency`. There is no gun-colour shader override.

This is a narrower compatibility adaptation, not a full port of the reference's
async readback/WriteThrough/SRT machinery. In particular, unresolved GPU-owned
tables can still require the larger coordinated SRT implementation.

All recent texture fixes, U3 brightness/pub handling, DOF removal, transition
cleanup, UI, settings and saves remain. No broad save/movie readback was restored.
The normal source/destination fallback paths remain for excluded dispatches.

## Testing and rollback

- `material-copy-test`: actual snapshot/order helper, stale CPU vs fresh GPU
  model, matching CPU/GPU destinations, neighbouring sentinels, failed source
  preparation/read and overlapping copies. This models ownership; it is not a
  real Vulkan dispatch test.
- `memory-backing-read-test`: actual runtime reader with synthetic VM metadata,
  split physical aliases, reserved/unmapped ranges, null/zero sizes and overflow.
- Existing texture, transition, pipeline, descriptor, SRT and movie tests pass.

Test the same U2 and U3 save, then cinematic return, death/reload and save switch.
Check guns, nearby materials, FPS and the full new log. The bounded GPU-source
readbacks can wait for GPU work; FPS neutrality has **not** been measured.

For an A/B comparison set `UNCHARTED_MATERIAL_COPY_SYNC=0` in extra environment
(inherited alias `BB_MATERIAL_COPY_SYNC=0`). It disables only this new copy path,
not the recent texture/cleanup changes. Remove it to restore default behaviour.

Backup including the previous package runtime:
`F:\Uncharted_Native_backups\before-material-copy-coherency-20261017`.
