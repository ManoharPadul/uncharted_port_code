#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prepares an Uncharted executable of the Nathan Drake Collection and starts uncharted-runtime.exe.

BB_GAME_DIR   the game folder (CUSA02343, CUSA02320, ...; the one with eboot.bin)
BB_EXE        u1 / u2 / u3 or an executable name (default u1: eboot.bin, the collection menu)
BB_USER_DIR   saves and shader caches (default user/ beside this script)
Extra arguments go to the Uncharted runtime. When the game starts another executable of the collection
(sceSystemServiceLoadExec), that one is prepared and started in its place.
The in-game "Apply and restart" runs this script again through BB_RESTART_COMMAND;
`--after PID` waits for the previous game process to end first (its GPU device and memory).
"""
import ctypes
import json
import os
from pathlib import Path
import subprocess
import sys

PORT = Path(__file__).resolve().parent
EXECUTABLES = {'u1': 'eboot.bin', 'u2': 'big2-ps4_Shipping.elf', 'u3': 'big3-ps4_Shipping.elf'}
LOADEXEC_EXIT = 101  # runtime_services.c: the game asked for another executable


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(1)


def report_gpu_merge_override(env):
    """Keep synchronous readback opt-in; clear stale overrides on normal launches."""
    allow_override = env.pop('BB_ALLOW_GPU_MERGE_OVERRIDE', None) == '1'
    if env.get('BB_GPU_MERGE') == '0':
        if allow_override:
            print('BB_GPU_MERGE=0 selects experimental synchronous readback; '
                  'the latest U2 test still asserted and reported lower FPS in this mode.')
        else:
            env.pop('BB_GPU_MERGE', None)
            print('Cleared stale BB_GPU_MERGE=0; the default GPU/CPU overlap fix is enabled.')


def renderer_game_profile(executable, title_id):
    name = str(executable).replace('\\', '/').rsplit('/', 1)[-1].lower()
    if name == 'big2-ps4_shipping.elf':
        return 'U2'
    if name == 'big3-ps4_shipping.elf':
        return 'U3'
    if name == 'eboot.bin' and title_id in {
            'CUSA03280', 'CUSA02320', 'CUSA02343', 'CUSA02344'}:
        return 'U1/collection eboot'
    return 'unselected'


def wait_for(pid):
    kernel32 = ctypes.windll.kernel32
    SYNCHRONIZE = 0x00100000
    handle = kernel32.OpenProcess(SYNCHRONIZE, False, pid)
    if handle:
        kernel32.WaitForSingleObject(handle, 30000)
        kernel32.CloseHandle(handle)


def no_console():
    """Started without a console (the launcher): console programs must not open their own."""
    return 0 if ctypes.windll.kernel32.GetConsoleWindow() else subprocess.CREATE_NO_WINDOW


def run_script(name, *args):
    # Inside the packaged executable (PyInstaller) the executable runs scripts itself.
    script = ['--script'] if getattr(sys, 'frozen', False) else []
    command = [sys.executable, *script, str(PORT / 'scripts' / name), *map(str, args)]
    # stdin given: the output handles are passed explicitly (a windowed child would get none).
    result = subprocess.run(command, stdin=subprocess.DEVNULL, creationflags=no_console())
    if result.returncode:
        sys.exit(result.returncode)


def find_executable(name):
    """bin/ (packaged), else out/ (built with build.sh)."""
    for candidate in (PORT / 'bin' / name, PORT / 'out' / name):
        if candidate.is_file():
            return candidate
    return None


def executable_name(value):
    return EXECUTABLES.get(value.lower(), value) if value else EXECUTABLES['u1']


def save_game_id(requested, executable):
    key = str(requested or '').lower()
    if key in ('u1', 'u2', 'u3'):
        return key
    name = Path(str(executable)).name.lower()
    if name == 'big2-ps4_shipping.elf':
        return 'u2'
    if name == 'big3-ps4_shipping.elf':
        return 'u3'
    if name == 'eboot.bin':
        return 'u1'
    return 'unknown'


def guest_executable_path(value):
    """Return the PS4 guest path used to scope Uncharted-specific renderer workarounds."""
    name = str(value).replace('\\', '/').rsplit('/', 1)[-1]
    return f'/app0/{name}' if name else ''


def prepare(game, exe, out):
    """boot-linked.bin for one executable, kept until the executable or the scripts change."""
    out.mkdir(parents=True, exist_ok=True)
    linked = out / 'boot-linked.bin'
    sources = [game / exe, *(PORT / 'scripts').glob('*.py'), *(game / 'sce_module').glob('*.prx')]
    if linked.is_file() and all(linked.stat().st_mtime >= s.stat().st_mtime for s in sources):
        return
    print(f'Preparing {exe} ...')
    run_script('prepare.py', game, '--out', out, '--exe', exe)
    run_script('link_modules.py', game, '--out', out, '--exe', exe)


def main():
    args = sys.argv[1:]
    if len(args) >= 2 and args[0] == '--after':
        wait_for(int(args[1]))
        args = args[2:]
    os.chdir(PORT)
    env = os.environ
    report_gpu_merge_override(env)
    # Game titles carry "™": the scripts must not fall back to the Windows code page.
    env['PYTHONUTF8'] = '1'
    env['PYTHONIOENCODING'] = 'utf-8'
    data = Path(env.get('BB_DATA_DIR', PORT))
    out_root = data / 'out'
    config_path = env.get('UNCHARTED_CONFIG') or env.get('BB_CONFIG') or str(data / 'uncharted.ini')
    env.setdefault('UNCHARTED_CONFIG', config_path)
    env.setdefault('BB_CONFIG', config_path)  # compatibility with the existing settings layer
    # Keyboard, mouse and controller bindings (the launcher's Controls page).
    env.setdefault('BB_INPUT_CONFIG', str(data / 'input.ini'))
    # The collection's renderer (all three games): the camera velocity pass of the motion blur
    # (its constants give the motion vectors), the compute pass after the scene is lit, before
    # the post-processing, where DLSS/FSR/TAA and frame generation take it, and the pass that
    # writes the finished picture before the UI (docs/upscaler.md).
    env.setdefault('BB_VELOCITY_PS', 'f4b18264')
    env.setdefault('BB_UPSCALE_BEFORE_CS', 'aec539f0')
    env.setdefault('BB_HUDLESS_PS', '484cdbf5')
    if not env.get('BB_FSR411_DIR') and not (PORT / 'fsr4_411').is_dir() and (data / 'fsr4_411').is_dir():
        env['BB_FSR411_DIR'] = str(data / 'fsr4_411')

    runtime = (Path(env['UNCHARTED_RUNTIME']) if env.get('UNCHARTED_RUNTIME') else
               Path(env['BB_PROBE']) if env.get('BB_PROBE') else
               find_executable('uncharted-runtime.exe'))
    if not runtime:
        runtime = find_executable('bb-probe.exe')  # legacy development-tree compatibility
    probe = runtime
    if not probe or not probe.is_file():
        fail('uncharted-runtime.exe not found: build it with build.sh (MSYS2 CLANG64) or use a packaged build.')
    # Development builds run from the MSYS2 tree: its CLANG64 DLLs (SDL3, FFmpeg, ...).
    if not (probe.parent / 'SDL3.dll').is_file():
        clang64 = Path(env.get('MSYS2_ROOT', r'C:\msys64')) / 'clang64' / 'bin'
        if clang64.is_dir():
            env['PATH'] = f'{clang64}{os.pathsep}{env.get("PATH", "")}'

    if not env.get('BB_GAME_DIR'):
        fail('Set BB_GAME_DIR to the game folder (the one with eboot.bin).')
    game = Path(env['BB_GAME_DIR'])
    if not (game / 'eboot.bin').is_file():
        fail(f'No eboot.bin in {game}.')
    requested_exe = env.get('BB_EXE', '')
    exe = executable_name(requested_exe)
    if requested_exe.lower() == 'u3' and not (game / exe).is_file():
        exe = 'eboot.bin'  # standalone U3 dumps contain only the title eboot
    initial_save_game_id = save_game_id(requested_exe, exe)
    first_executable = True
    user_dir = Path(env.get('BB_USER_DIR', data / 'user')).resolve()
    user_dir.mkdir(parents=True, exist_ok=True)
    # GPU caches (shaders, pipelines) beside the saves; read before main(), so set here.
    env.setdefault('BB_GPU_USER_DIR', str(user_dir))
    env.setdefault('BB_VBLANK_HZ', '60')
    # Match the PS4 guest-thread MXCSR used by the Linux fork. An explicit value
    # (including 0 to disable the override) remains respected.
    env.setdefault('BB_GUEST_MXCSR', '9fc0')
    loadexec = out_root / 'loadexec.txt'
    env['BB_LOADEXEC_FILE'] = str(loadexec)
    guest_argv = None
    while True:
        if not (game / exe).is_file():
            fail(f'No {exe} in {game}.')
        out = out_root / Path(exe).stem.split('-')[0]
        prepare(game, exe, out)
        # Existing preparation metadata: no extra hashing or per-frame work.
        try:
            provenance=json.loads((out/'analysis.json').read_text(encoding='utf-8'))
            metadata=provenance.get('sfo',{})
            print(f'Guest build: executable={exe}, title={metadata.get("TITLE_ID", "unknown")}, '
                  f'app_version={metadata.get("APP_VER", "unknown")}, '
                  f'sha256={provenance.get("source_sha256", "unknown")}')
        except (OSError, ValueError, AttributeError):
            print(f'Guest build: executable={exe}, preparation metadata unavailable')
        run_script('content_profile.py', game, '--out', out, '--sku', env.get('BB_CONTENT_SKU', 'full'))
        try:
            profile = json.loads((out / 'content-profile.json').read_text(encoding='utf-8'))
        except (OSError, ValueError):
            profile = {}
        title_id = (env.get('UNCHARTED_TITLE_ID') or env.get('BB_TITLE_ID') or
                    profile.get('title_id') or '')
        guest_executable = guest_executable_path(exe)
        env['BB_SAVE_GAME_ID'] = initial_save_game_id if first_executable else save_game_id('', exe)
        first_executable = False
        print(f'Uncharted fix profile: {renderer_game_profile(exe, title_id)} '
              f'(title {title_id or "unknown"}, executable {guest_executable or "unknown"})')
        if title_id:
            env['UNCHARTED_TITLE_ID'] = title_id
            env['BB_TITLE_ID'] = title_id
        # Renderer fix selectors need the guest path, not the UI's friendly `u2`/`u3` key.
        # Keep both names for compatibility with the inherited settings/runtime layer.
        env['UNCHARTED_EXEC_PATH'] = guest_executable
        env['BB_EXEC_PATH'] = guest_executable
        this = ['--run'] if getattr(sys, 'frozen', False) else [str(Path(__file__).resolve())]
        env['BB_EXE'] = exe
        env['BB_RESTART_COMMAND'] = subprocess.list2cmdline([sys.executable, *this, '--after', str(os.getpid()), *args])
        command = [str(probe), str(out / 'boot-linked.bin'), '--content-profile', str(out / 'content.bin'),
                   '--app0', str(game), '--user', str(user_dir), '--timeout', env.get('BB_TIMEOUT', '0')]
        if guest_argv:
            command += ['--guest-argv', str(guest_argv)]
        loadexec.unlink(missing_ok=True)
        # No stdin: an inherited pipe (shells such as Git Bash) cost the game its console output.
        code = subprocess.run([*command, *args], stdin=subprocess.DEVNULL, creationflags=no_console()).returncode
        if code != LOADEXEC_EXIT or not loadexec.is_file():
            return code
        lines = loadexec.read_text(encoding='utf-8', errors='replace').splitlines()
        target = Path(lines[0].replace('\\', '/')).name if lines else ''
        if not target:
            fail('The game asked for another executable without a name.')
        print(f'Switching to {target}')
        exe = target
        guest_argv = out_root / 'guest-argv.txt'
        guest_argv.write_text('\n'.join(lines) + '\n', encoding='utf-8')


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
