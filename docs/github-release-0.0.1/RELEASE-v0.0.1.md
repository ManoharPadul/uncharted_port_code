# Uncharted: The Nathan Drake Collection — v0.0.1

**Experimental Windows build · 17 October 2026**

Custom integration and launcher by **Manohar Padul (Mindro)**.

> This release is for testing, not a claim of complete compatibility. Crashes,
> incorrect textures, character/cloth defects and performance problems remain.
> No game files are included. Supply your own decrypted PS4 game dump.

## Download and install

Download **`uncharted-windows.zip`**, extract the whole archive, open
**`Uncharted.exe`**, select your game folder and choose U1, U2 or U3.
Keep every bundled folder with the executable. Back up existing saves and settings
before replacing a previous build; do not overwrite or delete your user data.

## Included changes

### Latest update: texture coherency and transition cleanup

- Follow-up material-copy coherency correction for reported black weapons in U2/U3:
  small known material constants are synchronized between guest memory and GPU
  storage in order. Recent texture and cleanup changes are retained. Users still
  report black guns in U2/U3; this correction is **not sufficient to resolve it**.

- Shared texture-cache corrections cover U1, U2 and U3, standalone and Collection.
  Writes through backing memory now notify the texture cache, so reloaded textures
  can refresh instead of retaining stale contents.
- Matching dirty-check hash ranges and per-mip baselines help preserve GPU-written
  textures. Large streamed read-only textures avoid unnecessary full-mip hashing.
- Image reuse checks both mip levels and array layers. Unrelated colour images
  are no longer associated with stencil solely because their addresses match.
- Save/movie handoffs preserve GPU-owned resources instead of broadly reading old
  scene data back into memory potentially reused by the incoming scene.
- Automatic cleanup at existing save-load/mount hooks and decoded-cinematic startup
  releases completed idle staging allocations and finishes deferred CPU-backed
  texture destruction. Current-frame buffers, held readbacks, in-flight allocations
  and live GPU-owned data are preserved; a small warm upload reserve is retained.
- GPU-image eviction now respects whether its contents can safely be preserved.
- Cleanup logs report retired image counts and released staging allocation MiB.
  Shader/pipeline caches, saves and settings are **not deleted**.

These changes target save/chapter-switch corruption and cached-memory pressure;
they are **not yet confirmed to fix every affected scene or out-of-memory crash**.
Not every death/checkpoint restart mounts a save, and in-engine cinematics may not
use the video decoder, so those paths do not necessarily trigger cleanup.
The separate decoder-end cinematic-skip test remains opt-in through
`Test-Cinematic-Skip.cmd`; it is not a confirmed skip-crash fix.

### Launcher and saves

- Custom Uncharted launcher, game selection, configuration and input controls.
- Save/load/overwrite interface and artwork support from the selected game dump.
- Version label changed to **0.0.1**; upstream update prompts remain removed.

### Rendering and resource safety

- U2/U3 depth-of-field removal retained.
- U3 brightness/exposure changes and pub/bathroom resource/material guards retained.
- Save/cinematic handoffs intended to address stale scene/weapon data updated with
  ownership-preserving handling described above.
- Treasure-effect descriptor guards reject oversized, truncated or implausible buffers.
- Texture-layout/footprint and formatted-buffer validation avoid several assertion paths.
- Samplers remain alive until queued GPU work can safely release them.
- Guest-visible DMA writes respect earlier host copies and deferred signals.
- Shader-permutation ownership and resource-table offset/stack/fault recovery corrected.
- Dedicated legacy reciprocal-square-root translation correction included.

### Audio and frame-reuse checks

- Actual MP3 decoding added through FFmpeg, replacing the codec-0 process stop.
  S16, S32 and float output, reset, partial input and output-buffer retries were tested.
- Existing ATRAC9 decoding retained. Unsupported codecs now return an error instead
  of explicitly terminating the process; this does not add AAC decoding.
- EOP tick-wait detection now handles more executable patterns, including
  SIB-addressed compares and near branches.
- EOP matching checked against all six local Collection/standalone U1/U2/U3
  executables using CPU-only fixtures, without executing the game code.

### Diagnostics and cache compatibility

- Startup logs identify executable, title ID, APP_VER and preparation SHA-256.
- Crash logs distinguish explicit `int 0x41` game halts and include more registers.
- Cache compatibility versions updated for changed shader/resource-table behavior;
  old user cache files were not deleted. First-use compilation can occur again.

## Verification

The runtime and launcher package built successfully. Focused loader, launcher,
resource-validation, sampler/cache-ownership, SRT fault/retry and MP3 decoding
tests passed. New texture-coherency, title-selector, decoder-lifecycle and transition
cleanup policy checks also pass; these do not exercise real Vulkan transitions.
The legacy shader-instruction test checks emitted IR structure,
not numerical GPU execution.

**These tests do not verify full chapters, complete save progression, all death/
reload transitions or all reported crashes. Gameplay retesting is required.**

## Known issues and limitations

- `iSubMesh < m_numSubMeshInstances` streaming crashes are not confirmed fixed.
  A current U2 report reproduces this when pressing Skip during a cinematic.
- `GetCsShaderByNameId` / `No CS shader with name` halts remain unresolved.
- Some U3 pub/gameplay crashes and black/incorrect materials still need verification.
- Floating/clipping, Nathan stretching and Sully/cloth/hair defects remain open.
- Low FPS, stutter, memory pressure and long-session crashes remain under investigation.
- A U1 user log ends in `ErrorOutOfDeviceMemory` after sustained texture-cache
  growth. Transition cleanup is not a complete VRAM-budget/allocation fallback fix;
  reliable operation on 4 GB or 8 GB VRAM is not established.
- Blue/incorrect textures after switching saves or chapters still need retesting
  with this update. Last-selected-save/Continue behaviour also needs verification.
- **DLSS/DLSS Frame Generation is not available in this package.**
- Required external FSR 4 assets are not included in this package.
- Larger asynchronous-readback/MT changes and experimental cloth/barrier switches
  were not imported wholesale. This release is not a full merge of every reference fix.

No per-frame whole-cache flush, new per-frame GPU wait, or replacement pacing
scheduler was added. Cleanup does wait at the hooked transitions and can increase
loading time or later allocation work. This is **not** a measured zero-FPS-impact guarantee.
60/120 FPS cannot be guaranteed across hardware and chapters.

For an A/B test, set `UNCHARTED_TRANSITION_CLEANUP=0` in the launcher's extra
environment to disable the new transition trim/start hook. This does not roll back
the shared texture fixes. Remove the variable to restore default cleanup.

## Report regressions

Send the complete **new** `user/last_run.log` from the active saves/user-data
directory, plus game/title ID/update, hardware, graphics settings and exact
chapter/reproduction steps. Keep the executable hash/version lines in the log.
The startup SHA-256 identifies the **game executable**, not the runtime build.
Also include the package name/download date, or SHA-256 of
`bin/uncharted-runtime.exe`, to identify which port build was tested. The log may
instead be directly inside the configured user-data directory.

Useful retests: load one save, switch chapters and return; die/reload; then start
and skip a cinematic separately. Include any `Uncharted transition cleanup` lines
and compare memory/FPS in the same scene with the same settings.

[Report an issue](https://github.com/ManoharPadul/uncharted_nathan_drake_collection_pc/issues)

Do not upload game files, keys, firmware, system modules or copyrighted assets.

## Credits and notices

Based on and adapted from [SuperMedo's Uncharted port](https://github.com/Supermedo/uncharted_pc),
[bc160201983's port](https://github.com/bc160201983/Uncharted-The-Nathan-Drake-Collection-PC-port),
[spacepepperoni's Linux fork](https://github.com/spacepepperoni/uncharted_Linux),
[Pepin208's Linux fork](https://github.com/Pepin208/uncharted_pc_linux),
[Felipe Prado's shared-renderer work](https://github.com/FelipePrado0/gow3_pc),
[Mindro's shadPS4 fixes](https://github.com/ManoharPadul/ShadPS4_Code),
[shadPS4](https://github.com/shadps4-emu/shadPS4) and the native-port work credited
in the README. Third-party code retains its license and attribution requirements.

Unofficial project; not affiliated with Sony, Naughty Dog, Bluepoint or PlayStation.
