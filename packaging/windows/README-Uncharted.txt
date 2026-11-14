Uncharted: The Nathan Drake Collection for Windows
===================================================

Version 1.0.1 — experimental compatibility build.

A native port: the original PS4 game code runs directly on Windows. No game files are
included. You need your own decrypted dump of the collection (CUSA02343, CUSA02320, ...;
the folder with eboot.bin, big2-ps4_Shipping.elf, big3-ps4_Shipping.elf, sce_sys,
u1data, u2data, u3data).

Requirements
- Windows 10 (1903 or later) or Windows 11, 64-bit.
- A Vulkan 1.3 graphics card with a current driver.
- About 8 GB of free memory (RAM + page file).
  Nothing else: Python and the libraries are inside this folder.

Starting
- Uncharted.exe opens the custom launcher. Select your dump on the Game page, choose U1, U2
  or U3, then start from Home.
- Play Uncharted.exe starts the game straight away with the settings saved in the
  launcher, without opening it (for shortcuts and Steam). Uncharted.exe --play does the same.
- The launcher can add a Steam shortcut or a desktop shortcut for the selected game.
- Your own covers: put u1.jpg, u2.jpg and u3.jpg (and a wide collection_banner.jpg for the
  top of the Play page) in a folder named art next to Uncharted.exe. Updates keep it.
- Performance page -> Frame rate: 60 FPS as on PS4, or 120 FPS. Gameplay keeps its normal speed
  and the cutscene videos still play at 60. Higher rates are experimental. Above your
  display's refresh rate use the Mailbox or Immediate presentation.
- Display page -> Anti-aliasing: TAA, AMD FSR 3.1 and AMD FSR 4 smooth the games' 1920x1080 picture
  with their own motion vectors, before their post-processing. NVIDIA DLSS and Intel XeSS are
  optional; this package's availability is listed below. Upscaling to a larger window or screen
  stays with FSR 1.
- Graphics page -> Frame generation: AMD FSR 3 Frame Generation (any GPU, 2x) shows generated frames
  between two game frames: 60 FPS becomes 120. NVIDIA DLSS Frame Generation is optional; see the
  availability note below. Use Mailbox or Immediate presentation and a display with that refresh
  rate. Menus and cutscene videos are shown as they are.
- Keyboard, mouse and controller work together and can be remapped in the launcher.
  Defaults: WASD move, mouse look, left button fire (R2), right button aim (L2), Space Cross,
  C Circle, F Square, E Triangle, Q/G L1/R1, Left Shift/V L3/R3, arrows and wheel d-pad,
  Escape/Enter Options, Tab touchpad. The cursor stays in the game window; hold Left Alt to
  free it. Insert opens the in-game settings menu. Bindings are saved in input.ini.
- Trophies: the three games' trophy lists are read from sce_sys\trophy\trophy01-03.trp in the game
  folder. A trophy the game awards shows as a notice at the top of the screen and on the launcher's
  Trophies page (BB_TROPHY_POPUP=0 in Advanced -> Environment hides the notice). Earned trophies
  are kept in user\trophy\ with the saves, one list per game.

Upscaler availability in this package
- FSR4 shader assets are included, but FSR4 selection and temporal stability are not confirmed.
- AMD FSR 3.1 frame generation is included (2x).
- NVIDIA DLSS / Frame Generation: @@DLSS_STATUS@@
- Intel XeSS: @@XESS_STATUS@@

Credits and notices
- NVIDIA DLSS SDK: https://github.com/NVIDIA/DLSS. When bundled, NVIDIA's nvngx_dlss.dll and
  nvngx_dlssg.dll are governed by NVIDIA's license; see the availability note above.
- Intel XeSS SDK: https://github.com/intel/xess. When bundled, libxess.dll is governed by Intel's
  Simplified Software License; see the availability note above.
- Video decoding and initial DLSS bridge work: https://github.com/eFMann/shadPS4-Bloodborne-DLSS-FSR
  (created by IFreemz, now maintained by eFMann). The bridge source has a separate license.
- FSR 3.1 upscaling and frame generation: https://github.com/FireBurn/FSR-Vulkan and AMD FidelityFX
  SDK. FSR4 shader assets: https://github.com/FireBurn/Q2RTX, built from AMD's published sources.
- Third-party components retain their own licenses.

Data
- Saves and shader caches: user\ next to Uncharted.exe (the launcher can pick another folder).
- Settings: uncharted.ini and input.ini next to Uncharted.exe; launcher options are in
  %APPDATA%\uncharted-launcher. Prepared game images are in out\.
- The log of the last run: user\last_run.log (the launcher's Log page shows it live).

Known problems
- Uncharted 3, Cartagena square (chapter 2): at high frame rates the game could close with
  "GPU crash: the graphics device was lost". Fixed in 0.3. If it still happens, set Frame
  rate to 60 on the Display page.
- Uncharted 3: green or black shapes can flash for one frame on some characters (also in
  shadPS4). Not fixed yet.

Custom launcher and branding by Manohar Padul (Mindro), based on SuperMedo's Uncharted PC port.
