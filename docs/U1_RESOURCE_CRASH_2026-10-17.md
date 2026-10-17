# U1 resource-table crash follow-up

Input: attachment `2017d42d-80f2-4d20-a918-9224178a5537/Pasted text.txt`.
Profile: CUSA02320, `/app0/eboot.bin` (U1/collection).
Fatal endpoint: `MapNumberConversion`, SNORM_NZ with data format 8, exit 23.
The log also contains many SRT walker fault patches. It does not prove whether
every bad descriptor came from that walker or from inactive/stale guest state.

Targeted changes:

- Use the reference port's no-conversion fallback for unsupported SNORM_NZ layouts,
  preserving the existing signed/raw interpretation instead of aborting. This is
  a crash fallback, not proof of correct original texture appearance.
- Fix immediate-left/dynamic-right SRT shifts: the count was itself shifted
  before it was used, producing the wrong table offset.
- Balance the saved pointer on failed child offset generation.
- Recover SRT read faults through a generated epilogue for the current invocation,
  restoring its entry stack and zeroing partial table output. This avoids both
  repeated exceptions for the remaining loads and permanent patches to shared code.
- Increment shader metadata version to regenerate old/patched SRT walkers. No
  user cache or save directories are deleted.

Windows regression target: `srt-crash-test`, covering the exact format fallback,
unchanged valid conversions, executed generated shifts, a real Windows fault
after a partial write/push, cleared output, and a successful retry of unchanged code.
This does not reproduce the full supplied gameplay scene; in-game retesting is
still required. No pacing, cloth clamps or per-frame synchronization added.
