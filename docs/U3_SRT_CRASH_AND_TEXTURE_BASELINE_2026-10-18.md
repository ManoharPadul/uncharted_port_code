# U3 material-sync test crash and texture baseline correction

User log: C:/Users/Mindro/.codex/attachments/be366856-9819-4a10-a0de-339bd2ec4005/Pasted text.txt.
Guest big3-ps4_Shipping.elf, CUSA02343 01.02. The opt-in SRT path ran and
downloaded several tables, then shader 0x0c936dd6 failed its generic preflight.
The deliberate unresolved-table stop in Info::RefreshFlatBuf ended the run with
code 23. This is a failure of the new test path, not proof of corrupt archives.
The old log does not identify the exact failing address or distinguish mapping
rejection, unaligned input and actual readback failure.

Corrections:

- Invalid/optional table preflight falls through to the actual native generated
  walker and its established fault-recovery epilogue. The new hook neither clears
  flat data itself nor treats this supported native recovery as a fatal GPU sync.
- Failed publication of an actual GPU-owned dirty range still stops its consumer;
  it is not silently accepted as synchronized. Logs distinguish this from absent
  tables and include the address/size.
- Exact SRT backing publication accepts unaligned byte ranges. x86 walkers may
  read them, and Vulkan buffer-copy valid usage does not impose dword alignment:
  https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdCopyBuffer.html.
- Texture mip hashes now have explicit validity bits. Large sampled textures
  seed a baseline at first upload, even if their normal size-based policy would
  skip hashing. Comparing an uninitialized zero or a hash from an older CPU
  upload is forbidden. CPU/GPU alias invalidation and blue-texture checks remain.
  This addresses a demonstrated policy gap, not a confirmed diagnosis of this
  user's gun material. No per-bind whole-image hash was added.

Full runtime build passed. SRT generated-walker tests (including unaligned nested
GPU pointers), texture policy, material copy and partial readback ownership tests
passed. Fifteen Python SRT/alias integration checks and scoped diff checks passed.

Main runtime installed while closed:
F:/Uncharted_Native/dist/uncharted-windows/bin/uncharted-runtime.exe
SHA256 D92BB6961502C0316511037A2B3615DF512F78DE92248B752A57E8A8B6A0ECB0.
Saves, settings and shader caches were not cleared. SRT remains opt-in; CPU worker
headroom remains on by default. Gun appearance, blue textures and scene FPS need
a new gameplay test. Floating/clipping and other historical bugs are not declared
resolved by this patch.

## Second live crash: precise ownership versus page filtering

The subsequent run stopped at shader 0x8f067540, table 0x1101f93070+48, after
several successful table downloads. It reached the real-publication-failure
branch, not the optional-table fallback. No backing-copy failure was logged.
The old exact download implementation still enumerated coarse dirty pages before
intersecting precise GPU ownership: if that first filter omitted a page, it
returned success with no copies and left the exact dirty bytes unresolved.

Exact downloads now enumerate the precise byte ranges directly; ordinary
fault-driven downloads keep their existing page filter. A regression explicitly
covers this ownership/page-state disagreement and asserts that exactly 48 bytes
are selected, without adjacent GPU data. Partial shadow retention and CPU-change
merge rules are unchanged. This corrects a concrete code-path mismatch; its role
in the live crash still requires a replay of that scene.

Runtime rebuilt and installed while closed, SHA256:
E16715E6D360C1BF023A926280541F38AC80F36E142C902A7E1F19AAD7E0F7B3.
The second crash log was preserved at
out/srt-recovery-20261018/u3-crash-8f067540.log before restarting U3 with SRT on.
Executable ownership, SRT, material and texture tests plus 15 integration checks
passed. This supersedes the preceding runtime hash. Gameplay verification pending.

## Candidate disabled after another live failure

The next replay again stopped at a required publication check, now shader
0x0c936dd6 at 0x1101b93070+32. The exact-byte enumeration change did NOT resolve
the live SRT failure. It must not be reported as a verified crash fix.
The missing specific failure details (arena validation versus publication versus
remaining ownership) still prevent a definitive root-cause claim.

Normal diagnostic scripts now explicitly disable SRT. Test-SRT-Material-Sync.cmd
also defaults OFF and only accepts `unsafe-experimental` to re-enable the unresolved
candidate. The ordinary executable was already default-off. A new real RangeSet
regression verifies partial subtraction and adjacent ownership, supplementing the
model-based tests; it passes, but that is not gameplay proof.
Further gun investigation should use bounded GPU-resource captures WITHOUT this
candidate. Blue-texture baseline changes and the other runtime fixes remain.

## First stable black-gun capture

With SRT disabled, the user reached the aimed-gun scene. The measured interval
reported 60 FPS, median 16.57 ms, p99 17.57 ms; that is only this scene/interval,
not a claim about crowd performance. The bounded capture saved 32 GPU buffers
and frame_1792309958.txt under dist/uncharted-windows/user/gpu-resource-diagnostics.
The 690-index gun draw uses vs b20635d6 / ps e23c9e31; the depth/material pass
also uses ps 3031e8c2. Its captured bound constants contain nonzero material and
lighting parameters. CPU-only zero vertex snapshots do not prove zero GPU data.

The resource count limit was reached by earlier vertex buffers, before the gun
sampled images. The capture policy now admits at most eight buffers, reserving
the remaining count for images without increasing the 32-resource/32-MiB limits.
The restarted U3 session additionally filters GPU-byte capture to e23c9e31 and
3031e8c2. This is a diagnostic-only change, not another rendering workaround.
Policy test and runtime build pass. Installed runtime SHA256:
5771B6F30704C57FCD508A8A4B98DFD2634CC07B5F5E0DCA2690268524DD95D5.
The user must re-enter the scene before the next trigger; no texture bytes from
the gun were obtained in the first capture, and no gun fix is claimed yet.
