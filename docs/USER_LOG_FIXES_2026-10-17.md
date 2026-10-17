# Follow-up on the eleven supplied user logs

Source folder: `F:\Games\PS4 Games\log`. This document supersedes claims that
all recorded problems are fixed. Several logs came from other builds/users.

## Implemented and tested

- `last_run (1).log`: codec-0 process stop removed. Implement actual MP3 decoding
  with already-bundled FFmpeg, padded compressed packets, existing AJM batch/
  stream/format/gapless sidebands, S16/S32/float output, reset and decoder teardown.
  ATRAC9 stays on LibAtrac9. Unsupported codecs return an error, not process exit.
  AAC decoding is not implemented by this change.
- `message (4).txt` / `message.txt`: broaden the EOP tick matcher to accept SIB
  comparisons, near branches and argument preparation before the assertion.
  Only an exact assertion-string reference and a success branch over that site
  are accepted. No original-success-branch replacement or generic assert bypass.
- Verify matcher via CPU-only fixtures for all six local U1/U2/U3 executables:
  CUSA02320 Collection and CUSA03280/281/282 standalone. Actual game code is never
  executed by those fixtures and source dumps are never modified.

Tests: `ajm-mp3-test` executes real AJM batches on a generated stereo 128-kbit/s
44100-Hz sine MP3. Checks real nonzero PCM in all three encodings, 16-byte MP3
codec-info ABI, reset equality, partial/malformed input and small-output retry.
Fixture generated with:

```text
ffmpeg -f lavfi -i sine=frequency=440:sample_rate=44100 -t 0.2 -ac 2 -c:a libmp3lame -b:a 128k -write_xing 0 -id3v2_version 0 out/test-audio/sine.mp3
```

Other tests: `test_probe.py` includes positive EOP variants and negative unrelated
conditions; `test_eop_game_patterns.py` is opt-in with UNCHARTED_TEST_GAME_ROOT.

## Still needs reproduction / not claimed fixed

- `last_run (2).log` / `message (3).txt`: game compute-shader name lookup halt.
  In the local Collection U2 binary, offset 0xc81994 is `int 0x41`, following
  GetCsShaderByNameId's failed lookup. It is not proof of a Vulkan cache failure.
  No bypass or guessed shader-ID replacement added.
- `message (2).txt`: streaming/submesh assertion. Prior treasure/resource guards
  target one possible corruption source, but no run confirms this user's crash
  resolved. Do not suppress the mesh bounds check.
- `log.txt` / `message (6).txt`: U3 0xd9c59b, related pub guards present; no fresh
  reproduction confirming the same failure fixed.
- `last_run.log`, `message (1).txt`, `message (5).txt`: remaining guest faults need
  version-matched executable/scene evidence. The local U1 code at 0x581a90 does not
  match the instruction implied by the old user's fault; arbitrary offset patches
  are unsafe. The write fault following MP3 stop in last_run (1) is unverified too.
- Memory-pressure warnings alone do not establish OOM as the crash cause.

New startup output records executable, title, APP_VER and the already-computed
preparation SHA-256 (no extra whole-file hash). Crash-only diagnostics distinguish
deliberate int-0x41 halts and report r8-r15; no extra per-frame logging/work.

## Performance and scope

No global GPU finishes, per-frame readbacks, queue-depth changes, FPS caps,
pacing scheduler changes, or cloth clamps added. Decoder allocations/conversion
occur on requested MP3 audio jobs only; the EOP retry executes only while the game
tries to recycle a frame whose tick is not ready. This avoids deliberately added
rendering overhead but does not prove zero FPS impact or guarantee 60 FPS.

Retained: custom UI/saves, U3 exposure/pub guards, U2/U3 DOF removal, save/movie
handoffs, SRT recovery and compatible upstream guards. No game files modified.
