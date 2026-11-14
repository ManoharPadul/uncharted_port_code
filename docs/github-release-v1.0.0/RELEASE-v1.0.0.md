# Uncharted: The Nathan Drake Collection for Windows — 1.0.0

**Experimental Windows compatibility build · 12 November 2026**

Custom launcher and integration by **Manohar Padul (Mindro)**.

> This is an experimental compatibility release, not a claim of complete
> compatibility. Crashes, incorrect textures, character/cloth defects and
> performance problems remain. No game files are included. Supply your own
> decrypted PS4 game dump.

## Download and install

Download **uncharted-windows.zip**, extract the complete archive, open
**Uncharted.exe**, select your game folder and choose U1, U2 or U3. Keep all
bundled folders together. Back up saves before replacing an older build.

The release also includes **uncharted-native-source-1.0.0.zip**, the matching
source snapshot for the packaged runtime.

## Included changes

### Launcher and UI

- Launcher version updated to **1.0.0** with Mindro branding and the existing
  dark/gold interface style.
- Separate game-folder selection for U1, U2 and U3, while retaining a shared
  collection-folder option.
- Carried forward the trophy page and earned-trophy notices from the 0.0.1 hot fix,
  with separate game artwork, game selection, save/load/overwrite controls and
  updated game/fix settings pages.
- Retained keyboard, mouse, controller, vibration, language, player-name,
  shortcuts, cheats, live logs and per-game settings.

### Rendering, fixes and stability

- Retained the U2/U3 depth-of-field option and U3 exposure/brightness work.
- Kept U2 exact GPU-result and mesh-raycaster options scoped to U2, with U2 convoy
  handling kept game-specific.
- Preserved small GPU-result readbacks used by weapon/material and brightness
  corrections; black weapons are still not certified fixed in every scene.
- U3 now uses the character raycaster copyback with a gate limited to character
  records. The latest log confirmed that mode was active, but gameplay correctness
  still needs retesting.
- Batched small GPU readbacks by arena so several ranges can share one side-queue
  submission instead of submitting and fencing each range separately. The new U3
  capture includes this path: its first three batch diagnostics each report one
  range in one arena submission, so this capture does not show multiple ranges
  being combined.
- Included resource/descriptor validation, DMA and frame-handoff ordering,
  transition/cache ownership corrections, job and crash handling, and improved
  startup/build diagnostics from the current runtime.
- Included MP3 decoding through FFmpeg alongside ATRAC9. AAC decoding is not
  implemented.

### Performance and graphics support

- Retained the 60 and 120 FPS targets, frame pacing controls, renderer diagnostics,
  FSR 1 scaling and temporal antialiasing options.
- Bundled the FSR4 shader asset folder. The latest U3 log reports FSR 3.1 active;
  FSR4 selection and shaking are not confirmed resolved.
- This package does not include the DLSS bridge or XeSS runtime.

## Verification and remaining work

The Windows runtime and launcher package built successfully. The ZIP passed its
integrity check, contains the launcher and runtime, and includes 213 FSR4 shader
files. The packaged runtime hash matched the staging runtime.

These checks verify package construction only; no complete playthrough was run for
this release. The supplied U3 capture ran from `dist/uncharted-windows`; the runtime
in that folder has the same SHA-256 as the v1.0.0 package runtime, so the batched
readback code was active. Across 56 logged windows it ranged from 56.5 to 120 FPS
(median 88.1, including low-load windows); the last heavy windows were about
62.9–70.7 FPS. In those heavy windows stage B was busy about 89–95% and
DispatchDirect accounted for about 30–45% of stage-A wait cycles. This points to
the CPU-side draw recorder becoming saturated, but the counters overlap and do not
measure hardware GPU utilization. The first three batch reports each had one range,
so they do not demonstrate readback consolidation or a same-scene before/after
gain. The log also had detailed frame instrumentation enabled; compare FPS with it
off. U2 logs vary by scene and show up to about 119 FPS in lighter sections; busy
scene FPS remains lower. No fixed 60/90/120 FPS performance claim is made.

The matching source snapshot contains the build source and FSR4 shader assets;
generated output, prepared game data, saves, user settings, caches and Git metadata
are excluded.

## Known issues

- U1/U2 streaming/submesh crashes, including
  iSubMesh < m_numSubMeshInstances, are not confirmed fixed.
- Some dumps halt in GetCsShaderByNameId with No CS shader with name.
- Black/incorrect weapons and U3 brightness transitions need visual testing.
- U3 sinking/floating/clipping needs retesting after the targeted gate and batched
  readbacks.
- FSR4 temporal shaking, low FPS, stutter, memory pressure and long-session
  stability remain under investigation.
- Trophy earning, saves, death/reload, chapter changes and complete playthroughs
  were not verified end-to-end in this release.

## Bug reports

Please attach the complete new user/last_run.log from the active user-data folder,
plus game, title ID, update version, hardware, settings, chapter/save point and
reproduction steps. Keep executable identity and hash lines in the log.

Do not upload game files, keys, firmware, system modules or copyrighted assets.

## Credits and license

Custom integration and launcher by **Manohar Padul (Mindro)**. The runtime adapts
GPL-2.0-or-later work from shadPS4, SuperMedo's Uncharted PC port and other
credited projects. Video decoding and initial DLSS bridge work are from
[shadPS4-Bloodborne-DLSS-FSR](https://github.com/eFMann/shadPS4-Bloodborne-DLSS-FSR),
created by IFreemz and now maintained by eFMann. FSR 3.1 upscaling and frame generation use
[FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan) and AMD FidelityFX SDK code. FSR4 shader assets
come from [FireBurn/Q2RTX](https://github.com/FireBurn/Q2RTX), built from AMD's published FidelityFX
sources. DLSS Super Resolution and Frame Generation integrations credit the
[NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS) and the bridge work above; NVIDIA's `nvngx_dlss.dll`
and `nvngx_dlssg.dll` are under NVIDIA's license. The source also credits the
[Intel XeSS SDK](https://github.com/intel/xess); `libxess.dll` is under Intel's Simplified Software
License. Third-party code and assets retain their own licenses. Keep applicable notices and make
corresponding source available when redistributing the runtime.

The v1.0.0 Windows package includes FSR4 shader assets and FSR 3.1 frame generation, but FSR4's
selection and temporal stability are not confirmed. It does not include the DLSS bridge,
`nvngx_dlss.dll`, `nvngx_dlssg.dll` or `libxess.dll`; DLSS (including DLSS 4 and Frame Generation) and
XeSS are unavailable in this build.

This unofficial project is not affiliated with Sony, Naughty Dog, Bluepoint Games
or PlayStation.
