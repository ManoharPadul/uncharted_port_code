#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Launcher for the Windows port of Uncharted: The Nathan Drake Collection (Tkinter).

Chooses the game folder, which of the three games to start, the display and console options,
and runs run.py with them as environment variables. Launcher options live in
%APPDATA%/uncharted-launcher/settings.json.

Frozen with PyInstaller the same Uncharted.exe also runs the game without the window
(`--play`), run.py (`--run`) and the preparation scripts (`--script`), so a packaged port
needs no Python installation.
"""
import ctypes
import json
import os
from pathlib import Path
import queue
import re
import runpy
import shutil
import subprocess
import sys
import threading
import time
import urllib.request

FROZEN = getattr(sys, 'frozen', False)
PORT_DIR = Path(sys.executable).resolve().parent if FROZEN else Path(__file__).resolve().parent.parent
sys.path.insert(0, str(PORT_DIR / 'scripts'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import trophies  # noqa: E402
import uncharted_i18n  # noqa: E402
DATA_DIR = Path(os.environ.get('BB_DATA_DIR', PORT_DIR))
CONFIG_DIR = Path(os.environ.get('APPDATA', Path.home())) / 'uncharted-launcher'
CONFIG_FILE = CONFIG_DIR / 'settings.json'
NAME = 'Uncharted'
AUTHOR = 'Manohar Padul (Mindro)'
# Launcher version displayed in the sidebar.
VERSION = '1.0.1'
MAX_LOG_LINES = 6000
NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)

GAMES = [
    ('u1', "Drake's Fortune", 'Uncharted 1 · 2007', 'eboot.bin'),
    ('u2', 'Among Thieves', 'Uncharted 2 · 2009', 'big2-ps4_Shipping.elf'),
    ('u3', "Drake's Deception", 'Uncharted 3 · 2011', 'big3-ps4_Shipping.elf'),
]
# Console language (system parameter 1), as the PS4 numbers them.
LANGUAGES = [('1', 'English (United States)'), ('18', 'English (United Kingdom)'), ('2', 'French'),
             ('22', 'French (Canada)'), ('4', 'German'), ('5', 'Italian'), ('3', 'Spanish'),
             ('20', 'Spanish (Latin America)'), ('7', 'Portuguese'), ('17', 'Portuguese (Brazil)'),
             ('6', 'Dutch'), ('8', 'Russian'), ('16', 'Polish'), ('19', 'Turkish'), ('21', 'Arabic'),
             ('0', 'Japanese'), ('9', 'Korean'), ('11', 'Chinese (Simplified)'), ('10', 'Chinese (Traditional)'),
             ('12', 'Finnish'), ('13', 'Swedish'), ('14', 'Danish'), ('15', 'Norwegian')]
PRESENT_MODES = [('Mailbox', 'Mailbox (low latency, no tearing)'), ('Fifo', 'FIFO (VSync)'),
                 ('FifoRelaxed', 'FIFO Relaxed'), ('Immediate', 'Immediate (tearing)')]
# The display rate the games run at (BB_VBLANK_HZ): they time gameplay with the real clock, and
# the prerecorded cutscenes keep 60 frames per second at every setting.
FRAME_RATES = [('60', '60 FPS (as on PS4)'), ('120', '120 FPS'), ('144', '144 FPS (experimental)'),
               ('165', '165 FPS (experimental)'), ('240', '240 FPS (experimental)')]
READBACKS = [('', 'Relaxed (default)'), ('0', 'Off'), ('2', 'Precise')]
FIX_TOGGLE = [('auto', 'Automatic (recommended)'), ('1', 'On'), ('0', 'Off')]
# The games render 1920x1080; the window (or the screen in fullscreen) gets that image scaled
# to its size: FSR 1 (EASU) or bilinear, then RCAS sharpening (BB_RCAS_ATTENUATION, lower
# is sharper).
WINDOW_SIZES = [('1280x720', '1280 × 720'), ('1600x900', '1600 × 900'),
                ('1920x1080', "1920 × 1080 (the games' own)"), ('2560x1440', '2560 × 1440'),
                ('3840x2160', '3840 × 2160 (4K)')]
SCALERS = [('fsr1', 'FSR 1 (AMD FidelityFX, sharp)'), ('bilinear', 'Smooth (bilinear)')]
SHARPENING = [('off', 'Off'), ('1000', 'Low'), ('500', 'Medium'), ('250', 'High'), ('0', 'Maximum')]
# Temporal anti-aliasing at the games' 1920x1080 (BB_UPSCALER): it takes the scene before the
# games' post-processing with their own motion vectors, so it replaces their edge smoothing.
ANTI_ALIASING = [('off', "Off (the game's own)"), ('taa', 'TAA'), ('fsr3', 'AMD FSR 3.1 (Native AA)'),
                 ('fsr4', 'AMD FSR 4 (Native AA)'), ('dlss', 'NVIDIA DLSS (DLAA, GeForce RTX)'),
                 ('xess', 'Intel XeSS')]
FSR411 = ('fsr411', 'AMD FSR 4.1.1 (Native AA)')
AA_SHARPNESS = [('0', 'Off'), ('0.2', 'Low'), ('0.4', 'Medium'), ('0.7', 'High')]
# Frames generated between two of the game's (BB_FRAME_GEN, BB_FRAME_GEN_MULTIPLIER).
FRAME_GENERATION = [('off', 'Off'), ('fsr3', 'AMD FSR 3 Frame Generation (any GPU)'),
                    ('dlss', 'NVIDIA DLSS Frame Generation (GeForce RTX 40/50)')]
LOW_LATENCY = [('0', 'Off'), ('1', 'On'), ('2', 'On + boost (NVIDIA GPU clocks stay up)')]
FRAME_GEN_MULTIPLIERS = [('2', '2× (one generated frame)'), ('3', '3× (DLSS on GeForce RTX 50)'),
                         ('4', '4× (DLSS on GeForce RTX 50)')]
# Controls (input.ini, read by the game: src/runtime_pad.c). Actions with their PS4 names, the
# default keys ("A|B": two bindings) and the default controller buttons (SDL names).
BUTTON_ACTIONS = [
    ('cross', 'Cross ✕', 'Space', 'a'), ('circle', 'Circle ○', 'C', 'b'),
    ('square', 'Square □', 'F', 'x'), ('triangle', 'Triangle △', 'E', 'y'),
    ('l1', 'L1', 'Q', 'leftshoulder'), ('r1', 'R1', 'G', 'rightshoulder'),
    ('l2', 'L2 (aim)', 'Mouse Right', 'lefttrigger'), ('r2', 'R2 (fire)', 'Mouse Left', 'righttrigger'),
    ('l3', 'L3', 'Left Shift', 'leftstick'), ('r3', 'R3', 'V', 'rightstick'),
    ('options', 'Options', 'Escape|Return', 'start'), ('touchpad', 'Touchpad', 'Tab', 'back'),
    ('up', 'D-pad up', 'Up', 'dpup'), ('down', 'D-pad down', 'Down', 'dpdown'),
    ('left', 'D-pad left', 'Left|Wheel Up', 'dpleft'), ('right', 'D-pad right', 'Right|Wheel Down', 'dpright'),
]
STICK_ACTIONS = [
    ('ls_up', 'Move forward', 'W'), ('ls_down', 'Move back', 'S'),
    ('ls_left', 'Move left', 'A'), ('ls_right', 'Move right', 'D'),
    ('rs_up', 'Look up', 'I'), ('rs_down', 'Look down', 'K'),
    ('rs_left', 'Look left', 'J'), ('rs_right', 'Look right', 'L'),
]
DEFAULT_KEYS = {a: k for a, _t, k, _p in BUTTON_ACTIONS} | {a: k for a, _t, k in STICK_ACTIONS}
DEFAULT_PAD = {a: p for a, _t, _k, p in BUTTON_ACTIONS}
PAD_BUTTONS = [('a', 'A / Cross'), ('b', 'B / Circle'), ('x', 'X / Square'), ('y', 'Y / Triangle'),
               ('leftshoulder', 'LB / L1'), ('rightshoulder', 'RB / R1'),
               ('lefttrigger', 'LT / L2'), ('righttrigger', 'RT / R2'),
               ('leftstick', 'Left stick click / L3'), ('rightstick', 'Right stick click / R3'),
               ('start', 'Start / Options'), ('back', 'Back / Share'), ('touchpad', 'Touchpad click'),
               ('dpup', 'D-pad up'), ('dpdown', 'D-pad down'), ('dpleft', 'D-pad left'),
               ('dpright', 'D-pad right'), ('misc1', 'Share / Mic (misc)'), ('paddle1', 'Paddle 1'),
               ('paddle2', 'Paddle 2'), ('paddle3', 'Paddle 3'), ('paddle4', 'Paddle 4'),
               ('none', 'Not assigned')]
MOUSE_SENSITIVITY = [('0.25', '0.25'), ('0.5', '0.5'), ('0.75', '0.75'), ('1.0', '1.0 (default)'),
                     ('1.25', '1.25'), ('1.5', '1.5'), ('2.0', '2.0'), ('2.5', '2.5'), ('3.0', '3.0'),
                     ('4.0', '4.0')]
# Tk key names → SDL key names (letters and digits map to themselves, upper case).
TK_KEYS = {'space': 'Space', 'Return': 'Return', 'Escape': 'Escape', 'Tab': 'Tab', 'BackSpace': 'Backspace',
           'Shift_L': 'Left Shift', 'Shift_R': 'Right Shift', 'Control_L': 'Left Ctrl',
           'Control_R': 'Right Ctrl', 'Alt_R': 'Right Alt', 'Caps_Lock': 'CapsLock', 'Up': 'Up',
           'Down': 'Down', 'Left': 'Left', 'Right': 'Right', 'Delete': 'Delete', 'Home': 'Home',
           'End': 'End', 'Prior': 'PageUp', 'Next': 'PageDown', 'minus': '-', 'equal': '=',
           'bracketleft': '[', 'bracketright': ']', 'semicolon': ';', 'apostrophe': "'", 'comma': ',',
           'period': '.', 'slash': '/', 'backslash': '\\', 'grave': '`', 'KP_Enter': 'Keypad Enter',
           'KP_Add': 'Keypad +', 'KP_Subtract': 'Keypad -', 'KP_Multiply': 'Keypad *',
           'KP_Divide': 'Keypad /', 'KP_Decimal': 'Keypad .', 'KP_Delete': 'Keypad .',
           'KP_Insert': 'Keypad 0', 'KP_End': 'Keypad 1', 'KP_Down': 'Keypad 2', 'KP_Next': 'Keypad 3',
           'KP_Left': 'Keypad 4', 'KP_Begin': 'Keypad 5', 'KP_Right': 'Keypad 6', 'KP_Home': 'Keypad 7',
           'KP_Up': 'Keypad 8', 'KP_Prior': 'Keypad 9'}
# Insert opens the in-game settings menu; Left Alt frees the mouse cursor.
RESERVED_KEYS = {'Insert': 'Insert opens the in-game settings menu.',
                 'Alt_L': 'Left Alt frees the mouse cursor while held.'}

APP_DEFAULTS = {'game_dir': '', 'game_dir_u1': '', 'game_dir_u2': '', 'game_dir_u3': '',
                'user_dir': '', 'start': 'u1', 'language': '1', 'ui_language': '',
                'player_name': '',
                'fullscreen': False, 'present_mode': 'Mailbox', 'frame_rate': '60', 'show_fps': False,
                'skip_friends_notice': True, 'low_latency': '0',
                'jitter': True, 'fsr4_invert_jitter': False,
                'dlss_xess_invert_jitter': False, 'frame_stats': False,
                'readbacks': '',
                'window_size': '1920x1080', 'scaler': 'fsr1', 'sharpening': '500',
                'anti_aliasing': 'off', 'aa_sharpness': '0.2', 'frame_generation': 'off',
                'full_res_textures': False, 'hires_shadows': False,
                'disable_gpu_texture_alias_refresh': False, 'disable_transition_cleanup': False,
                'frame_gen_multiplier': '2', 'extra_env': '', 'close_on_play': False,
                'u2_exact_gpu_results': 'auto', 'u2_mesh_raycaster_copies': 'auto',
                'u3_scalar_copy_pipeline': 'auto',
                'aim_turret_focus': 'auto', 'brightness_flicker_fix': 'auto',
                'depth_of_field': 'auto',
                'small_video_memory_mode': 'auto', 'idle_worker_sleep': 'auto',
                'ps4_thread_priorities': 'auto', 'small_buffer_readback': 'auto',
                'u2_convoy_fix': 'auto', 'u3_sinking_fix': 'auto',
                'weapon_table_sync': 'auto',
                'button_prompts': 'auto', 'pad_vibration': True, 'pad_vibration_strength': '100',
                'trophy_game': 'u1',
                'art_banner': '', 'art_u1': '', 'art_u2': '', 'art_u3': '', 'steam_art': '', 'art_crops': {},
                'shortcut_name': 'Uncharted: The Nathan Drake Collection', 'shortcut_icon': '',
                **{f'{game}_infinite_{cheat}': False
                   for game, _title, _subtitle, _exe in GAMES for cheat in ('health', 'ammo')},
                'mouse_look': True, 'mouse_sensitivity': '1.0', 'mouse_invert_y': False,
                'pad_invert_y': False, 'key_bindings': {}, 'pad_bindings': {}}

UI_LANGUAGE = 'en'


def _(text):
    """Translate launcher text, keeping English as the fallback."""
    return uncharted_i18n.translate(UI_LANGUAGE, text)


# ---------------------------------------------------------------------------------------------
# Command line roles of the frozen executable.

def attach_stdio():
    """A windowed executable starts without sys.stdout; inherited pipes or a console still exist."""
    import msvcrt
    for name, std in (('stdout', -11), ('stderr', -12)):
        if getattr(sys, name) is not None:
            continue
        stream = None
        handle = ctypes.windll.kernel32.GetStdHandle(std)
        if handle and handle != ctypes.c_void_p(-1).value:
            try:
                stream = open(msvcrt.open_osfhandle(handle, os.O_WRONLY), 'w', encoding='utf-8',
                              errors='replace', buffering=1)
            except OSError:
                stream = None
        setattr(sys, name, stream or open(os.devnull, 'w'))


def run_role(argv):
    """--run [args]: run.py; --script <file> [args]: a preparation script. Returns an exit code."""
    attach_stdio()
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(line_buffering=True)
        except (AttributeError, ValueError):
            pass
    if argv[0] == '--script':
        path, sys.argv = argv[1], argv[1:]
    else:
        path = str(PORT_DIR / 'run.py')
        sys.argv = [path, *argv[1:]]
    try:
        runpy.run_path(path, run_name='__main__')
    except SystemExit as stop:
        return stop.code if isinstance(stop.code, int) else (0 if stop.code is None else 1)
    return 0


def run_command():
    return [sys.executable, '--run'] if FROZEN else [sys.executable, str(PORT_DIR / 'run.py')]


# ---------------------------------------------------------------------------------------------
# Settings.

def load_json(path, default):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8-sig'))
    except (OSError, ValueError):
        return default


def ini_path():
    configured = os.environ.get('UNCHARTED_CONFIG') or os.environ.get('BB_CONFIG')
    if configured:
        return Path(configured)
    path = DATA_DIR / 'uncharted.ini'
    legacy = DATA_DIR / 'bbport.ini'
    if not path.exists() and legacy.is_file():
        try:
            legacy.replace(path)
        except OSError:
            return legacy
    return path


SHARED_INI_FIELDS = {
    'anti_aliasing': 'upscaler',
    'aa_sharpness': 'sharpness',
    'frame_generation': 'frame_gen',
    'frame_gen_multiplier': 'frame_gen_multiplier',
    'show_fps': 'show_fps',
    'jitter': 'jitter',
    'fsr4_invert_jitter': 'fsr4_invert_jitter',
    'dlss_xess_invert_jitter': 'dlss_xess_invert_jitter',
    'depth_of_field': 'effect_dof',
}


def read_ini_values():
    """Read the settings shared by the launcher and the in-game port menu."""
    values = {}
    try:
        lines = ini_path().read_text(encoding='utf-8-sig').splitlines()
    except OSError:
        return values
    for line in lines:
        if '=' in line and not line.lstrip().startswith('#'):
            key, value = line.split('=', 1)
            values[key.strip()] = value.strip()
    return values


def apply_ini_settings(settings, values=None):
    """Make the shared INI the source of truth after in-game menu edits."""
    values = read_ini_values() if values is None else values
    if 'upscaler' in values and values['upscaler'] in {v for v, _ in ANTI_ALIASING} | {'fsr411'}:
        settings['anti_aliasing'] = values['upscaler']
    if 'sharpness' in values:
        try:
            parsed = float(values['sharpness'])
            if 0.0 <= parsed <= 2.0:
                sharpness = f'{parsed:.2f}'.rstrip('0').rstrip('.')
                settings['aa_sharpness'] = sharpness
        except ValueError:
            pass
    if values.get('sharpen') in {'0', 'false', 'False', 'off'}:
        # The launcher slider represents effective sharpening, not just a strength whose
        # renderer-side enable switch may still be off.
        settings['aa_sharpness'] = '0'
    if 'frame_gen' in values and values['frame_gen'] in {v for v, _ in FRAME_GENERATION}:
        settings['frame_generation'] = values['frame_gen']
    if 'frame_gen_multiplier' in values and values['frame_gen_multiplier'] in {v for v, _ in FRAME_GEN_MULTIPLIERS}:
        settings['frame_gen_multiplier'] = values['frame_gen_multiplier']
    if 'show_fps' in values:
        settings['show_fps'] = values['show_fps'] not in {'0', 'false', 'False', 'off'}
    for field in ('jitter', 'fsr4_invert_jitter', 'dlss_xess_invert_jitter'):
        key = SHARED_INI_FIELDS[field]
        if key in values:
            settings[field] = values[key] not in {'0', 'false', 'False', 'off'}
    if 'effect_dof' in values and values['effect_dof'] in {'0', '1'}:
        settings['depth_of_field'] = values['effect_dof']
    return values


def write_ini_values(updates):
    """Rewrite selected keys while preserving unrelated and future settings."""
    if not updates:
        return
    path = ini_path()
    try:
        lines = path.read_text(encoding='utf-8-sig').splitlines()
    except OSError:
        lines = []
    written = set()
    out = []
    for line in lines:
        if '=' in line and not line.lstrip().startswith('#'):
            key = line.split('=', 1)[0].strip()
            if key in updates:
                out.append(f'{key}={updates[key]}')
                written.add(key)
                continue
        out.append(line)
    out.extend(f'{key}={value}' for key, value in updates.items() if key not in written)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('\n'.join(out) + '\n', encoding='utf-8')


def set_ini(key, value):
    """uncharted.ini (read by the game; the in-game menu edits it): one key rewritten in place."""
    write_ini_values({key: value})


def game_info(folder, own_game=None):
    """{'title', 'id', 'version', 'games': [keys present]} of a game folder, or None."""
    folder = Path(folder or '.')
    games = [key for key, _n, _s, exe in GAMES if (folder / exe).is_file()]
    own_exe = next((exe for key, _n, _s, exe in GAMES if key == own_game), None)
    if own_game and own_game not in games and (
            (folder / 'eboot.bin').is_file() or (own_exe and (folder / own_exe).is_file())):
        games.append(own_game)
    if not (folder / 'eboot.bin').is_file() and not (own_exe and (folder / own_exe).is_file()):
        return None
    info = {'title': 'Uncharted', 'id': folder.name, 'version': '?',
            'games': games}
    try:
        from prepare import sfo
        values = sfo((folder / 'sce_sys/param.sfo').read_bytes())
        info.update(title=values.get('TITLE', info['title']).replace('™', '').strip(),
                    id=values.get('TITLE_ID', info['id']), version=values.get('APP_VER', '?'))
    except (OSError, ValueError, ImportError):
        pass
    return info


def game_folder(settings, key):
    """A per-game dump takes precedence; an empty path uses the collection folder."""
    return str(settings.get(f'game_dir_{key}', '') or settings.get('game_dir', '')).strip()


def available_games(settings):
    """Game keys found in the collection folder or any configured separate game folder."""
    present = set((game_info(settings.get('game_dir')) or {}).get('games', ()))
    for key, _title, _subtitle, _exe in GAMES:
        own = str(settings.get(f'game_dir_{key}', '') or '').strip()
        if own:
            present.update((game_info(own, key) or {}).get('games', ()))
    return present


def selected_game_info(settings, key):
    """Metadata for the selected title, with all found titles included for the library cards."""
    own = str(settings.get(f'game_dir_{key}', '') or '').strip()
    folder = own or settings.get('game_dir', '')
    info = game_info(folder, key if own else None)
    if not info:
        info = game_info(settings.get('game_dir'))
    if not info:
        for candidate, _title, _subtitle, _exe in GAMES:
            own = str(settings.get(f'game_dir_{candidate}', '') or '').strip()
            if own and (info := game_info(own, candidate)):
                break
    if info:
        info['games'] = sorted(available_games(settings), key=lambda item: next(
            i for i, (game, *_rest) in enumerate(GAMES) if game == item))
    return info


def display_refresh_rate():
    """Refresh rate of the main display in Hz, or None."""
    try:
        class DevMode(ctypes.Structure):
            _fields_ = [('name', ctypes.c_wchar * 32), ('spec', ctypes.c_ushort), ('driver', ctypes.c_ushort),
                        ('size', ctypes.c_ushort), ('extra', ctypes.c_ushort), ('fields', ctypes.c_ulong),
                        ('position', ctypes.c_long * 2), ('orientation', ctypes.c_ulong),
                        ('fixed', ctypes.c_ulong), ('color', ctypes.c_short * 5), ('form', ctypes.c_wchar * 32),
                        ('logpixels', ctypes.c_ushort), ('bits', ctypes.c_ulong), ('width', ctypes.c_ulong),
                        ('height', ctypes.c_ulong), ('flags', ctypes.c_ulong), ('frequency', ctypes.c_ulong),
                        ('rest', ctypes.c_ulong * 8)]
        mode = DevMode()
        mode.size = ctypes.sizeof(DevMode)
        if ctypes.windll.user32.EnumDisplaySettingsW(None, -1, ctypes.byref(mode)) and mode.frequency > 1:
            return int(mode.frequency)
    except (AttributeError, OSError):
        pass
    return None


def fsr411_assets():
    """FSR 4.1.1 needs its model assets, built from AMD's DLL (docs/upscaler.md)."""
    return bool(os.environ.get('BB_FSR411_DIR')) or any(
        (folder / 'fsr4_411').is_dir() for folder in (PORT_DIR, DATA_DIR))


def input_ini_path():
    return Path(os.environ.get('BB_INPUT_CONFIG', DATA_DIR / 'input.ini'))


def write_input_ini(s):
    """input.ini: the keyboard, mouse and controller bindings the game reads at start."""
    keys = {**DEFAULT_KEYS, **(s.get('key_bindings') or {})}
    pad = {**DEFAULT_PAD, **(s.get('pad_bindings') or {})}
    lines = ['# Uncharted controls (written by the launcher, Controls page)',
             f"mouse_look={1 if s.get('mouse_look', True) else 0}",
             f"mouse_sensitivity={s.get('mouse_sensitivity') or '1.0'}",
             f"mouse_invert_y={1 if s.get('mouse_invert_y') else 0}",
             f"pad_invert_y={1 if s.get('pad_invert_y') else 0}",
             f"pad_vibration={1 if s.get('pad_vibration', True) else 0}",
             f"pad_vibration_strength={s.get('pad_vibration_strength', '100')}"]
    lines += [f'key.{action}={keys.get(action, "")}' for action in DEFAULT_KEYS]
    lines += [f'pad.{action}={pad.get(action, "none")}' for action in DEFAULT_PAD]
    path = input_ini_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    return path


def game_environment(s, start=None):
    # The in-game settings menu writes the same INI the launcher reads. Don't let a stale
    # launcher profile override those edits when starting via Play or the command-line mode.
    s = dict(s)
    apply_ini_settings(s)
    dof = str(s.get('depth_of_field', 'auto'))
    if dof in {'auto', '0', '1'}:
        write_ini_values({'effect_dof': '1' if dof == 'auto' else dof})
    env = dict(os.environ)
    executable = str(start or s['start'])
    own_folder = str(s.get(f'game_dir_{executable}', '') or '').strip()
    game = game_info(own_folder or s['game_dir'], executable if own_folder else None) or {}
    title_id = str(game.get('id') or '')
    config = str(ini_path())
    env['UNCHARTED_CONFIG'] = config
    env['BB_CONFIG'] = config  # compatibility for existing runtime settings code
    try:
        env['BB_INPUT_CONFIG'] = str(write_input_ini(s))
    except OSError:
        pass
    env['BB_GAME_DIR'] = s['game_dir']
    for key, _title, _subtitle, _exe in GAMES:
        own_folder = str(s.get(f'game_dir_{key}', '') or '').strip()
        if own_folder:
            env[f'BB_GAME_DIR_{key.upper()}'] = own_folder
        else:
            env.pop(f'BB_GAME_DIR_{key.upper()}', None)
    env['BB_EXE'] = executable
    # Renderer fixes compare the guest path (not the launcher's u1/u2/u3 selection key).
    # run.py normalizes this again after resolving loadexec/title-specific executables.
    guest_executable = next((exe for key, _title, _subtitle, exe in GAMES
                             if key == executable), executable)
    guest_path = f'/app0/{Path(guest_executable).name}'
    env['UNCHARTED_EXEC_PATH'] = guest_path
    env['UNCHARTED_TITLE_ID'] = title_id
    env['BB_EXEC_PATH'] = guest_path
    env['BB_TITLE_ID'] = title_id
    # U3 emits many scalar-copy compute packets; optionally keep them on the ordered recorder
    # instead of draining it for every DispatchDirect. U1/U2 retain the conservative behavior.
    env.pop('BB_PIPELINE_SCALAR_HLE', None)
    scalar_copy_pipeline = str(s.get('u3_scalar_copy_pipeline', 'auto'))
    if executable == 'u3' and scalar_copy_pipeline != '0':
        env['BB_PIPELINE_SCALAR_HLE'] = '1'
    elif executable == 'u3' and scalar_copy_pipeline == '0':
        env['BB_PIPELINE_SCALAR_HLE'] = '0'
    if s['user_dir']:
        env['BB_USER_DIR'] = s['user_dir']
    env['BB_LANGUAGE'] = s['language']
    if str(s['player_name']).strip():
        env['BB_USER_NAME'] = str(s['player_name']).strip()
    if s.get('skip_friends_notice', True):
        env['BB_OFFLINE_NPID'] = '1'
    else:
        env.pop('BB_OFFLINE_NPID', None)
    env['BB_FULLSCREEN'] = '1' if s['fullscreen'] else '0'
    env['BB_PRESENT_MODE'] = s['present_mode']
    env['BB_VBLANK_HZ'] = str(s.get('frame_rate') or '60')
    env['BB_WINDOW_SIZE'] = str(s.get('window_size') or '1920x1080')
    env['BB_FSR1'] = '1' if s.get('scaler', 'fsr1') == 'fsr1' else '0'
    sharpening = str(s.get('sharpening') or 'off')
    env['BB_RCAS'] = '0' if sharpening == 'off' else '1'
    if sharpening != 'off':
        env['BB_RCAS_ATTENUATION'] = sharpening
    env['BB_UPSCALER'] = str(s.get('anti_aliasing') or 'off')
    env['BB_FSR_SHARPNESS'] = str(s.get('aa_sharpness') or '0')
    env['BB_FRAME_GEN'] = str(s.get('frame_generation') or 'off')
    env['BB_FRAME_GEN_MULTIPLIER'] = str(s.get('frame_gen_multiplier') or '2')
    env['BB_LOW_LATENCY'] = str(s.get('low_latency') or '0')
    if s.get('frame_stats'):
        env['BB_FRAME_STATS'] = '1'
    env['BB_BUTTON_PROMPTS'] = str(s.get('button_prompts') or 'auto')
    env['BB_CHEATS'] = ','.join(
        f'{game}:{cheat}' for game, _title, _subtitle, _exe in GAMES for cheat in ('health', 'ammo')
        if s.get(f'{game}_infinite_{cheat}'))
    if s.get('readbacks'):
        env['UNCHARTED_READBACKS'] = str(s['readbacks'])
    exact_gpu = str(s.get('u2_exact_gpu_results', 'auto'))
    if exact_gpu in ('0', '1'):
        # BB_GPU_MERGE=0 is the exact, synchronous path. Keep it opt-in capable despite the
        # runtime's default safety guard; the normal automatic U2 profile remains unchanged.
        env['BB_GPU_MERGE'] = '0' if exact_gpu == '1' else '1'
        if exact_gpu == '1':
            env['BB_ALLOW_GPU_MERGE_OVERRIDE'] = '1'
        else:
            env.pop('BB_ALLOW_GPU_MERGE_OVERRIDE', None)
    else:
        env.pop('BB_GPU_MERGE', None)
        env.pop('BB_ALLOW_GPU_MERGE_OVERRIDE', None)
    mesh_copies = str(s.get('u2_mesh_raycaster_copies', 'auto'))
    if mesh_copies in ('0', '1'):
        env['BB_SCALAR_COPY64_SYNC'] = '2' if mesh_copies == '1' else '0'
        env['BB_SCALAR_COPY64_DEFER'] = '1' if mesh_copies == '1' else '0'
    else:
        env.pop('BB_SCALAR_COPY64_SYNC', None)
        env.pop('BB_SCALAR_COPY64_DEFER', None)
    aim_focus = str(s.get('aim_turret_focus', 'auto'))
    if aim_focus in ('0', '1'):
        env['BB_TINY_READBACK'] = aim_focus
    else:
        env.pop('BB_TINY_READBACK', None)
    small_readback = str(s.get('brightness_flicker_fix', s.get('small_buffer_readback', 'auto')))
    if small_readback in ('0', '1'):
        env['BB_READBACK_SMALL_BUFFERS'] = small_readback
    else:
        env.pop('BB_READBACK_SMALL_BUFFERS', None)
    vram_mode = str(s.get('small_video_memory_mode', 'auto'))
    if vram_mode in ('0', '1'):
        # The low-memory path is the default up to 8 GiB; BB_VRAM_LEGACY=1 opts out.
        env['BB_VRAM_LEGACY'] = '0' if vram_mode == '1' else '1'
    else:
        env.pop('BB_VRAM_LEGACY', None)
    worker_sleep = str(s.get('idle_worker_sleep', 'auto'))
    if worker_sleep in ('0', '1'):
        env['BB_JOB_SLEEP'] = worker_sleep
    else:
        env.pop('BB_JOB_SLEEP', None)
    thread_priorities = str(s.get('ps4_thread_priorities', 'auto'))
    if thread_priorities in ('0', '1'):
        env['BB_THREAD_PRIO'] = thread_priorities
    else:
        env.pop('BB_THREAD_PRIO', None)
    u2_convoy_fix = str(s.get('u2_convoy_fix', 'auto'))
    if u2_convoy_fix in ('0', '1'):
        env['BB_CONVOY_SINK'] = u2_convoy_fix
    else:
        env.pop('BB_CONVOY_SINK', None)
    u3_sinking_fix = str(s.get('u3_sinking_fix', 'auto'))
    if u3_sinking_fix in ('0', '1'):
        env['BB_COPY64_EOP_READBACK'] = u3_sinking_fix
        env['BB_READBACK_SMALL_GATE'] = u3_sinking_fix
        env['BB_COPY64_EOP_GATE'] = u3_sinking_fix
    else:
        # Automatic keeps the character raycaster publication ordered: wait only for the
        # copy64 records before the EOP label. Gating every small GPU result (On) is
        # substantially more expensive and is only needed as a broader compatibility fallback.
        env['BB_COPY64_EOP_READBACK'] = '1'
        env['BB_COPY64_EOP_GATE'] = '1'
        env['BB_READBACK_SMALL_GATE'] = '0'
    weapon_sync = str(s.get('weapon_table_sync', 'auto'))
    if weapon_sync in ('0', '1'):
        env['UNCHARTED_WEAPON_TABLE_SYNC'] = weapon_sync
    else:
        env.pop('UNCHARTED_WEAPON_TABLE_SYNC', None)
    for item in str(s['extra_env']).split():
        if '=' in item:
            key, value = item.split('=', 1)
            env[key] = value
    # Keep the launcher choice authoritative over inherited or stale Advanced/extra_env values.
    # DLSS Neural Rendering was removed; ignore stale launcher and inherited settings.
    env.pop('BB_DLSS_NR', None)
    env['UNCHARTED_HIRES_SHADOWS'] = '1' if s.get('hires_shadows', False) else '0'
    env['UNCHARTED_FULL_RES_TEXTURES'] = '1' if s.get('full_res_textures', False) else '0'
    # Restore the texture coherency and scene handoff paths used by the v1.0.0 runtime.
    # Keep this choice authoritative over stale Advanced/extra_env overrides during the A/B test.
    env['BB_GPU_TEXTURE_ALIAS_REFRESH'] = '0' if s.get('disable_gpu_texture_alias_refresh', False) else '1'
    env['UNCHARTED_TRANSITION_CLEANUP'] = '0' if s.get('disable_transition_cleanup', False) else '1'
    env['UNCHARTED_HANDOFF_CPU_REFRESH'] = '1'
    # One-shot diagnostic scripts set this in the parent process. Keep that explicit
    # request from being masked by a stale saved Advanced/extra_env entry.
    if 'BB_FRAME_STATS' in os.environ:
        env['BB_FRAME_STATS'] = os.environ['BB_FRAME_STATS']
    env['PYTHONUNBUFFERED'] = '1'
    env['PYTHONIOENCODING'] = 'utf-8'
    return env


# ---------------------------------------------------------------------------------------------
# Surfaces: charcoal panels and the GoW launcher's blood-red accent, with Uncharted artwork.

BG, PANEL, SURFACE, CARD, LINE = '#0d0b0b', '#161212', '#161212', '#1d1717', '#2a2222'
TEXT, MUTED, GOLD, GOLD_HI, GOLD_DIM = '#e6e0d8', '#8a817a', '#a4161a', '#c81e25', '#742024'
CARD_HI = '#261d1d'
COLORS = {'surface': SURFACE, 'card': CARD, 'card_hi': CARD_HI, 'line': LINE, 'text': TEXT, 'muted': MUTED,
          'gold': GOLD, 'gold_hi': GOLD_HI, 'track': '#2c2e33', 'knob': '#9a958b', 'knob_on': '#f7f1e2',
          'button': '#241919', 'button_hi': '#351b1d'}
# Sidebar icons (Segoe Fluent Icons on Windows 11, Segoe MDL2 Assets on Windows 10).
NAV_ICONS = {'play': '\ue768', 'graphics': '\ue7f4', 'performance': '\ue9d9', 'game': '\ue7fc',
             'fixes': '\ue90f', 'cheats': '\ue945', 'trophies': '\ue734', 'advanced': '\ue713'}
TROPHY_COLORS = {'P': '#9fd0f5', 'G': GOLD, 'S': '#cfd3da', 'B': '#cf8548'}
RUST, RUST_HI = GOLD, GOLD_HI


class Launcher:
    def __init__(self, root, tk, ttk, filedialog, messagebox):
        global UI_LANGUAGE
        self.tk, self.ttk, self.filedialog, self.messagebox = tk, ttk, filedialog, messagebox
        self.root = root
        saved_settings = load_json(CONFIG_FILE, {})
        self.app = {**APP_DEFAULTS, **saved_settings}
        # Keep the existing readback choice when upgrading profiles from the earlier UI label.
        if 'brightness_flicker_fix' not in saved_settings and 'small_buffer_readback' in saved_settings:
            self.app['brightness_flicker_fix'] = saved_settings['small_buffer_readback']
        UI_LANGUAGE = uncharted_i18n.language_code(self.app.get('ui_language', ''))
        self.configure_art()
        apply_ini_settings(self.app)
        self.shared_ini_baseline = {field: self.app.get(field) for field in SHARED_INI_FIELDS}
        self.vars = {}
        self.process = self.job = None
        self.entered, self.last_problem, self.stopping = False, '', False
        self.output = queue.Queue()
        self.ui_calls = queue.Queue()
        self.banner_key = self.banner_scaled = self.cover_image = None
        self.card_hot = None
        self.info = None
        root.title(f'{NAME} — The Nathan Drake Collection for Windows · by {AUTHOR}')
        root.configure(bg=BG)
        self.dpi = root.winfo_fpixels('1i') / 96.0
        root.geometry(f'{self.px(1180)}x{self.px(860)}')
        root.minsize(self.px(1040), self.px(760))
        self.set_icon()
        self.load_fonts()
        self.style()
        self.build()
        self.show('play')
        root.protocol('WM_DELETE_WINDOW', self.close)
        root.after(100, self.drain_output)

    def px(self, size):
        return int(size * self.dpi)

    def set_icon(self):
        try:
            self.root.iconbitmap(default=str(PORT_DIR / 'launcher' / 'uncharted.ico'))
        except self.tk.TclError:
            pass

    def load_fonts(self):
        """Cinzel for headings (Uncharted-style capitals); Segoe UI for body text."""
        from uncharted_fonts import font_path

        self.brand_family = 'Cinzel'
        for name in ('Cinzel-Regular.ttf', 'Cinzel-SemiBold.ttf', 'Cinzel-Bold.ttf'):
            path = font_path(name)
            if path:
                try:
                    ctypes.windll.gdi32.AddFontResourceExW(str(path), 0x10, 0)
                except (AttributeError, OSError):
                    pass
        if not font_path('Cinzel-Bold.ttf'):
            self.brand_family = 'Georgia'
        self.font_brand_xl = (self.brand_family, 24, 'bold')
        self.font_brand_lg = (self.brand_family, 18, 'bold')
        self.font_brand_md = (self.brand_family, 13, 'bold')
        self.font_brand_sm = (self.brand_family, 10)
        self.font_ui = ('Segoe UI', 10)
        self.font_ui_sm = ('Segoe UI', 9)
        self.font_ui_md = ('Segoe UI Semibold', 10)
        self.font_button = ('Segoe UI Semibold', 10)
        self.font_play = ('Segoe UI Semibold', 13)
        self.font_title = ('Segoe UI Semibold', 22)
        self.font_card = ('Segoe UI Semibold', 9)
        import tkinter.font as tkfont
        families = set(tkfont.families(self.root))
        icons = next((f for f in ('Segoe Fluent Icons', 'Segoe MDL2 Assets') if f in families), None)
        self.font_icon = (icons, 13) if icons else None
        self.font_icon_sm = (icons, 11) if icons else None

    # ---- look --------------------------------------------------------------------------------
    def check_images(self):
        """16 px (DPI-scaled) check box images: the clam theme draws a cross."""
        tk = self.tk
        n = max(14, int(16 * self.dpi))
        images = []
        for checked in (False, True):
            image = tk.PhotoImage(width=n + self.px(8), height=n)
            image.put(GOLD if checked else '#6a5c40', to=(0, 0, n, n))
            image.put('#1a1408' if checked else CARD, to=(1, 1, n - 1, n - 1))
            if checked:
                x0, y0, x1, y1, x2, y2 = .22 * n, .52 * n, .42 * n, .72 * n, .78 * n, .28 * n
                width = max(1, round(n / 9))
                for t in range(40):
                    f = t / 39
                    for x, y in ((x0 + (x1 - x0) * f, y0 + (y1 - y0) * f), (x1 + (x2 - x1) * f, y1 + (y2 - y1) * f)):
                        image.put(GOLD, to=(int(x), int(y), int(x) + width, int(y) + width))
            images.append(image)
        self.check_off, self.check_on = images

    def style(self):
        s = self.ttk.Style(self.root)
        s.theme_use('clam')
        self.check_images()
        s.element_create('Nd.indicator', 'image', self.check_off, ('selected', self.check_on), sticky='')
        s.layout('TCheckbutton', [('Checkbutton.padding', {'sticky': 'nswe', 'children': [
            ('Nd.indicator', {'side': 'left', 'sticky': ''}),
            ('Checkbutton.focus', {'side': 'left', 'sticky': 'w', 'children': [
                ('Checkbutton.label', {'sticky': 'nswe'})]})]})])
        base = self.font_ui
        self.root.option_add('*TCombobox*Listbox.background', CARD)
        self.root.option_add('*TCombobox*Listbox.foreground', TEXT)
        self.root.option_add('*TCombobox*Listbox.selectBackground', RUST)
        self.root.option_add('*TCombobox*Listbox.font', base)
        s.configure('.', background=SURFACE, foreground=TEXT, fieldbackground=CARD, bordercolor=LINE,
                    lightcolor=LINE, darkcolor=LINE, troughcolor=CARD, focuscolor=GOLD, font=base)
        s.configure('TFrame', background=SURFACE)
        s.configure('Shell.TFrame', background=SURFACE)
        s.configure('Card.TFrame', background=CARD)
        s.configure('TLabel', background=CARD, foreground=TEXT)
        s.configure('Shell.TLabel', background=SURFACE, foreground=TEXT)
        s.configure('Muted.TLabel', background=CARD, foreground=MUTED, font=('Segoe UI', 9))
        s.configure('ShellMuted.TLabel', background=SURFACE, foreground=MUTED, font=('Segoe UI', 9))
        s.configure('Section.TLabel', background=SURFACE, foreground=GOLD_DIM,
                    font=(self.brand_family, 10, 'bold'))
        s.configure('TCheckbutton', background=SURFACE, foreground=TEXT, padding=(0, 3))
        s.map('TCheckbutton', background=[('active', SURFACE)], foreground=[('disabled', MUTED)])
        s.configure('Ghost.TButton', background=CARD, foreground=MUTED, padding=(16, 8), borderwidth=0)
        s.map('Ghost.TButton', background=[('active', CARD)], foreground=[('active', TEXT)])
        s.configure('TCombobox', arrowcolor=GOLD, foreground=TEXT, padding=(8, 5), bordercolor=CARD_HI,
                    lightcolor=CARD_HI, darkcolor=CARD_HI, background=CARD_HI, arrowsize=14)
        s.map('TCombobox', fieldbackground=[('readonly', CARD_HI)], foreground=[('readonly', TEXT)],
              selectbackground=[('readonly', CARD_HI)], selectforeground=[('readonly', TEXT)],
              bordercolor=[('focus', GOLD_DIM)], lightcolor=[('focus', GOLD_DIM)], background=[('active', '#2a2c31')])
        s.configure('TEntry', foreground=TEXT, insertcolor=TEXT, padding=(8, 5), fieldbackground=CARD_HI,
                    bordercolor=CARD_HI, lightcolor=CARD_HI, darkcolor=CARD_HI)
        s.map('TEntry', bordercolor=[('focus', GOLD_DIM)], lightcolor=[('focus', GOLD_DIM)])
        s.configure('TButton', background='#221f1a', foreground=TEXT, padding=(14, 7), borderwidth=0)
        s.map('TButton', background=[('active', '#322c24'), ('disabled', PANEL)], foreground=[('disabled', MUTED)])
        s.configure('Play.TButton', background=GOLD, foreground='#1a1408', font=('Segoe UI', 13, 'bold'),
                    padding=(42, 12), borderwidth=0)
        s.map('Play.TButton', background=[('active', '#f3d78a'), ('disabled', '#3a3428')],
              foreground=[('disabled', '#8a8070'), ('active', '#1a1408')])
        s.configure('Vertical.TScrollbar', background='#2a2c31', arrowcolor=MUTED, troughcolor=SURFACE,
                    bordercolor=SURFACE, lightcolor='#2a2c31', darkcolor='#2a2c31', gripcount=0, arrowsize=12)
        s.map('Vertical.TScrollbar', background=[('active', '#3a3d44')])

    # ---- widget helpers ----------------------------------------------------------------------
    def var(self, key):
        if key not in self.vars:
            value = self.app.get(key, APP_DEFAULTS[key])
            v = self.tk.BooleanVar(value=bool(value)) if isinstance(APP_DEFAULTS[key], bool) \
                else self.tk.StringVar(value=str(value))
            self.vars[key] = v
        return self.vars[key]

    def choice(self, parent, key, options, width=36):
        var = self.var(key)
        values = [v for v, _t in options]
        box = self.ttk.Combobox(parent, values=[_(t) for _v, t in options], state='readonly', width=width)
        if var.get() not in values:
            var.set(values[0])

        def show(*_args):
            box.current(values.index(var.get()) if var.get() in values else 0)
        show()
        box.bind('<<ComboboxSelected>>', lambda _e: var.set(values[box.current()]))
        var.trace_add('write', show)
        return box

    def next_row(self, parent):
        return parent.grid_size()[1]

    def target(self, parent):
        """Where a page's rows go: its current card (one is opened when rows come before a section)."""
        if parent in self.page_cards:
            if self.page_cards[parent] is None:
                self.new_card(parent, None)
            self.page_cards[parent].refit()
            return self.page_cards[parent].inner
        return parent

    def new_card(self, page, title):
        from uncharted_widgets import Card
        card = Card(self.tk, page, COLORS, self.px, title, self.font_card)
        card.canvas.grid(row=self.next_row(page), column=0, columnspan=2, sticky='ew', pady=(0, self.px(14)))
        self.page_cards[page] = card
        return card

    def toggle(self, parent, variable, background=CARD):
        from uncharted_widgets import Toggle
        return Toggle(self.tk, parent, variable, COLORS, self.px, background)

    def pill(self, parent, text, command, kind='secondary', background=CARD, padding=(16, 8), icon=None):
        from uncharted_widgets import PillButton
        return PillButton(self.tk, parent, text, command, COLORS, self.px,
                          self.font_play if kind == 'primary' and icon else self.font_button, kind,
                          background, padding, icon, self.font_icon_sm)

    def row(self, parent, title, widget, hint=None):
        parent = self.target(parent)
        r = self.next_row(parent)
        self.ttk.Label(parent, text=title).grid(row=r, column=0, sticky='nw', padx=(0, 24), pady=(9, 0))
        widget.grid(row=r, column=1, sticky='w', pady=(5, 0), in_=parent)
        widget.lift()
        if hint:
            self.ttk.Label(parent, text=hint, style='Muted.TLabel', wraplength=self.px(560), justify='left').grid(
                row=r + 1, column=1, sticky='w', pady=(3, 4))
        return widget

    def check(self, parent, key, title, hint=None):
        parent = self.target(parent)
        r = self.next_row(parent)
        line = self.tk.Frame(parent, bg=CARD)
        line.grid(row=r, column=0, columnspan=2, sticky='w', pady=(7, 0))
        self.toggle(line, self.var(key)).pack(side='left')
        label = self.tk.Label(line, text=title, bg=CARD, fg=TEXT, font=self.font_ui, cursor='hand2')
        label.pack(side='left', padx=(self.px(12), 0))
        label.bind('<Button-1>', lambda _e: self.var(key).set(not self.var(key).get()))
        if hint:
            self.ttk.Label(parent, text=hint, style='Muted.TLabel', wraplength=self.px(640), justify='left').grid(
                row=r + 1, column=0, columnspan=2, sticky='w', padx=(self.px(52), 0), pady=(2, 2))

    def note(self, parent, text, top=12):
        parent = self.target(parent)
        self.ttk.Label(parent, text=text, style='Muted.TLabel', wraplength=self.px(680), justify='left').grid(
            row=self.next_row(parent), column=0, columnspan=2, sticky='w', pady=(top, 0))

    def section(self, parent, title, top=18):
        if parent in self.page_cards:
            return self.new_card(parent, title).inner
        self.ttk.Label(parent, text=title, style='Section.TLabel').grid(
            row=self.next_row(parent), column=0, columnspan=2, sticky='w', pady=(top, 2))
        return parent

    def folder(self, parent, key, title, prompt, hint=None, on_change=None):
        var = self.var(key)
        holder = self.tk.Frame(self.target(parent), bg=CARD)
        self.ttk.Entry(holder, textvariable=var, width=54).pack(side='left')

        def browse():
            current = Path(var.get()).expanduser() if var.get() else PORT_DIR
            if not current.is_dir():
                current = PORT_DIR if PORT_DIR.is_dir() else Path.cwd()
            chosen = self.filedialog.askdirectory(title=prompt, initialdir=str(current), mustexist=True)
            if chosen:
                var.set(str(Path(chosen)))
        self.pill(holder, _('Browse…'), browse, padding=(14, 6)).pack(side='left', padx=(8, 0))
        self.pill(holder, _('Open'), lambda: self.open_path(var.get(), key), kind='ghost',
                  padding=(12, 6)).pack(side='left', padx=(4, 0))
        if on_change:
            var.trace_add('write', lambda *_a: on_change())
        return self.row(parent, title, holder, hint)

    def page(self, name, title, subtitle):
        tk = self.tk
        outer = tk.Frame(self.content, bg=SURFACE)
        shell = tk.Frame(outer, bg=SURFACE)
        shell.pack(fill='both', expand=True, padx=self.px(18), pady=(self.px(14), 0))
        head = tk.Frame(shell, bg=SURFACE)
        head.pack(fill='x', padx=self.px(26), pady=(self.px(18), self.px(14)))
        tk.Label(head, text=title.upper(), bg=SURFACE, fg=GOLD_HI, font=self.font_brand_lg).pack(anchor='w')
        tk.Label(head, text=subtitle, bg=SURFACE, fg=MUTED, font=self.font_ui).pack(anchor='w', pady=(2, 0))
        # The page body scrolls when it is taller than the window (Display holds many options).
        body = tk.Frame(shell, bg=SURFACE)
        body.pack(fill='both', expand=True)
        canvas = tk.Canvas(body, bg=SURFACE, highlightthickness=0, bd=0)
        bar = self.ttk.Scrollbar(body, orient='vertical', command=canvas.yview)
        canvas.configure(yscrollcommand=bar.set)
        canvas.pack(side='left', fill='both', expand=True)
        inner = self.ttk.Frame(canvas, style='Shell.TFrame', padding=(26, 0, 26, 12))
        inner.columnconfigure(1, weight=1)
        self.page_cards[inner] = None
        window = canvas.create_window(0, 0, window=inner, anchor='nw')

        def fit(_event=None):
            canvas.itemconfigure(window, width=canvas.winfo_width())
            canvas.configure(scrollregion=(0, 0, canvas.winfo_width(), inner.winfo_reqheight()))
            if inner.winfo_reqheight() > canvas.winfo_height():
                bar.pack(side='right', fill='y')
            else:
                bar.pack_forget()
                canvas.yview_moveto(0)
        inner.bind('<Configure>', fit)
        canvas.bind('<Configure>', fit)

        self.scrollers[name] = (canvas, bar)
        self.pages[name] = outer
        return inner

    def on_wheel(self, event):
        """The mouse wheel scrolls the page under the pointer (also over its buttons and lists;
        lists do not change their choice); while a control is being bound it is the binding."""
        if getattr(self, 'capturing', None):
            return self.captured_wheel(event)
        scroller = self.scrollers.get(self.current_page)
        if scroller:
            canvas, bar = scroller
            x, y = self.root.winfo_pointerxy()
            inside = (canvas.winfo_rootx() <= x < canvas.winfo_rootx() + canvas.winfo_width() and
                      canvas.winfo_rooty() <= y < canvas.winfo_rooty() + canvas.winfo_height())
            if inside and bar.winfo_ismapped():
                canvas.yview_scroll(-1 * (event.delta // 120), 'units')
        return 'break'

    # ---- layout ------------------------------------------------------------------------------
    def build(self):
        tk, ttk = self.tk, self.ttk
        side_w = self.px(248)
        side = tk.Frame(self.root, bg=BG, width=side_w)
        side.pack(side='left', fill='y')
        side.pack_propagate(False)
        brand_wrap = side_w - 36
        tk.Label(side, text='UNCHARTED', bg=BG, fg=GOLD, font=self.font_brand_lg, anchor='w').pack(
            anchor='w', padx=18, pady=(28, 0))
        tk.Label(side, text='NATHAN DRAKE', bg=BG, fg=MUTED, font=self.font_brand_sm, anchor='w').pack(
            anchor='w', padx=18, pady=(8, 0))
        tk.Label(side, text='COLLECTION', bg=BG, fg=MUTED, font=self.font_brand_sm, anchor='w').pack(
            anchor='w', padx=18, pady=(1, 0))
        tk.Label(side, text=_('by {}').format(AUTHOR), bg=BG, fg=TEXT, font=self.font_ui_md,
                 anchor='w', wraplength=brand_wrap, justify='left').pack(anchor='w', padx=18, pady=(10, 0))
        tk.Label(side, text=_('version {}').format(VERSION), bg=BG, fg='#5c564c', font=self.font_ui_sm,
                 anchor='w').pack(anchor='w', padx=18, pady=(1, 16))
        tk.Frame(side, bg=LINE, height=1).pack(fill='x', padx=18, pady=(0, 14))
        self.nav, self.nav_pills, self.nav_icons, self.nav_marks, self.current_page = {}, {}, {}, {}, None
        for name, title in (('play', _('Home')), ('graphics', _('Graphics')),
                            ('performance', _('Performance')), ('game', _('Game')),
                            ('fixes', _('Fixes')), ('cheats', _('Cheats')), ('trophies', _('Trophies')),
                            ('advanced', _('Advanced'))):
            row = tk.Frame(side, bg=BG, cursor='hand2')
            row.pack(fill='x', padx=(0, 12), pady=2)
            mark = tk.Frame(row, bg=BG, width=self.px(3))
            mark.pack(side='left', fill='y')
            pill = tk.Frame(row, bg=BG, cursor='hand2')
            pill.pack(side='left', fill='x', expand=True, padx=(self.px(9), 0))
            widgets = [row, pill]
            if self.font_icon:
                icon = tk.Label(pill, text=NAV_ICONS[name], bg=BG, fg=MUTED, font=self.font_icon,
                                padx=self.px(12), pady=self.px(9), cursor='hand2')
                icon.pack(side='left')
                self.nav_icons[name] = icon
                widgets.append(icon)
            item = tk.Label(pill, text=title, bg=BG, fg=TEXT, anchor='w', font=self.font_ui_md,
                            padx=self.px(2 if self.font_icon else 14), pady=self.px(9), cursor='hand2')
            item.pack(side='left', fill='x', expand=True)
            widgets.append(item)
            for widget in widgets:
                widget.bind('<Button-1>', lambda _e, n=name: self.show(n))
                widget.bind('<Enter>', lambda _e, n=name: self._nav_hover(n, True))
                widget.bind('<Leave>', lambda _e, n=name: self._nav_hover(n, False))
            self.nav[name], self.nav_pills[name], self.nav_marks[name] = item, pill, mark
        tk.Frame(side, bg=BG).pack(fill='both', expand=True)
        self.side = side
        self.side_note = tk.Label(side, text=_('Customized by Manohar Padul (Mindro).\nBased on SuperMedo’s Uncharted PC port.'),
                                  bg=BG, fg=MUTED, font=('Segoe UI', 9), justify='left',
                                  wraplength=side_w - 36)
        self.side_note.pack(anchor='w', padx=18, pady=(0, 18))

        tk.Frame(self.root, bg=LINE, width=1).pack(side='left', fill='y')
        right = tk.Frame(self.root, bg=SURFACE)
        right.pack(side='left', fill='both', expand=True)
        bar = tk.Frame(right, bg=PANEL, height=self.px(78))
        bar.pack(fill='x', side='bottom')
        bar.pack_propagate(False)
        tk.Frame(bar, bg=LINE, height=1).pack(fill='x')
        dock = tk.Frame(bar, bg=PANEL)
        dock.pack(fill='both', expand=True)
        self.status = tk.Label(dock, text='', bg=PANEL, fg=MUTED, font=('Segoe UI', 10), anchor='w', justify='left')
        self.status.pack(side='left', padx=24, pady=14)
        self.play_button = self.pill(dock, _('Play'), self.play, kind='primary', background=PANEL,
                                     padding=(30, 9), icon='\ue768' if self.font_icon else None)
        self.play_button.pack(side='right', padx=(10, 22), pady=12)
        self.stop_button = self.pill(dock, _('Stop'), self.stop, background=PANEL, padding=(24, 9),
                                     icon='\ue71a' if self.font_icon else None)
        self.stop_button.configure(state='disabled')
        self.stop_button.pack(side='right', pady=12)
        self.content = tk.Frame(right, bg=SURFACE)
        self.content.pack(fill='both', expand=True)

        self.pages, self.scrollers, self.page_cards = {}, {}, {}
        self.root.bind_all('<MouseWheel>', self.on_wheel)
        self.root.bind_class('TCombobox', '<MouseWheel>', self.on_wheel)
        self.build_play()
        self.build_game()
        self.build_cheats()
        self.build_trophies()
        self.build_display()
        self.build_performance()
        self.build_fixes()
        self.build_controls()
        self.build_advanced()
        self.build_log()
        self.refresh()

    def _nav_style(self, name, active=False, hover=False):
        if active:
            bg, fg, icon = '#211819', TEXT, GOLD_HI
        elif hover:
            bg, fg, icon = '#191314', TEXT, TEXT
        else:
            bg, fg, icon = BG, MUTED, MUTED
        self.nav_pills[name].configure(bg=bg)
        self.nav[name].configure(bg=bg, fg=fg)
        if name in self.nav_icons:
            self.nav_icons[name].configure(bg=bg, fg=icon)
        self.nav_marks[name].configure(bg=GOLD if active else BG)

    def _nav_hover(self, name, inside):
        if name == self.current_page:
            return
        self._nav_style(name, hover=inside)

    def _card_hover(self, key):
        if self.card_hot == key:
            return
        self.card_hot = key
        for name in self.cards:
            self.draw_card(name)

    def show(self, name):
        for page in self.pages.values():
            page.pack_forget()
        self.pages[name].pack(fill='both', expand=True)
        self.current_page = name
        for n in self.nav:
            self._nav_style(n, active=(n == name))
        if name == 'play':
            self.refresh()

    def image_path(self, title, current=''):
        """Choose and validate a local image."""
        initial = Path(current).expanduser().parent if current else PORT_DIR
        if not initial.is_dir():
            initial = PORT_DIR if PORT_DIR.is_dir() else Path.cwd()
        chosen = self.filedialog.askopenfilename(
            title=title, initialdir=str(initial),
            filetypes=[(_('Image files'), '*.png *.jpg *.jpeg *.webp *.ico'), (_('All files'), '*.*')])
        if not chosen:
            return ''
        try:
            from PIL import Image
            with Image.open(chosen) as image:
                image.verify()
        except (OSError, ValueError) as error:
            self.messagebox.showerror(NAME, _('This image could not be opened: {}').format(error))
            return ''
        return str(Path(chosen))

    def enable_image_drop(self, widget, callback):
        """Accept Explorer drops if tkinterdnd2 is available; clicking still works without it."""
        try:
            from tkinterdnd2 import DND_FILES
            widget.drop_target_register(DND_FILES)
            widget.dnd_bind('<<Drop>>', lambda event: callback(self.root.tk.splitlist(event.data)[0]))
        except (ImportError, self.tk.TclError, AttributeError, IndexError):
            pass

    def edit_artwork(self):
        window = self.tk.Toplevel(self.root)
        window.title(_('Edit artwork'))
        window.configure(bg=PANEL)
        window.transient(self.root)
        window.grab_set()
        shell = self.tk.Frame(window, bg=PANEL)
        shell.pack(fill='both', padx=self.px(22), pady=self.px(18))
        self.tk.Label(shell, text=_('Choose an image to edit'), bg=PANEL, fg=TEXT,
                      font=self.font_title).pack(anchor='w', pady=(0, self.px(12)))
        choices = [('art_banner', _('Collection banner'), (1600, 450), 'banner')]
        choices += [(f'art_{key}', _(title), (600, 900), key)
                    for key, title, _subtitle, _exe in GAMES]
        for key, title, size, crop_key in choices:
            self.pill(shell, title, lambda k=key, t=title, s=size, c=crop_key: (
                window.destroy(), self.edit_launcher_art(k, t, s, c)),
                background=PANEL, padding=(16, 8)).pack(fill='x', pady=3)
        self.pill(shell, _('Cancel'), window.destroy, kind='ghost', background=PANEL).pack(
            anchor='e', pady=(self.px(10), 0))
        window.bind('<Escape>', lambda _event: window.destroy())

    def edit_art(self, key, title, size, crop_key, initial_path=None, initial_crop=None):
        """Preview, position and save one local image without copying it into the project."""
        from PIL import Image, ImageTk
        import uncharted_art

        window = self.tk.Toplevel(self.root)
        window.title(title)
        window.configure(bg=PANEL)
        window.transient(self.root)
        window.grab_set()
        window.resizable(False, False)
        path = self.tk.StringVar(value=self.app.get(key, '') if initial_path is None else initial_path)
        saved = (self.app.setdefault('art_crops', {}).get(crop_key, {})
                 if initial_crop is None else initial_crop)
        result = {'value': None}
        zoom = self.tk.DoubleVar(value=float(saved.get('zoom', 1.0)))
        focus_x = self.tk.DoubleVar(value=float(saved.get('x', 0.5)))
        focus_y = self.tk.DoubleVar(value=float(saved.get('y', 0.5)))
        preview_w = self.px(560)
        preview_h = max(self.px(180), round(preview_w * size[1] / size[0]))
        if preview_h > self.px(390):
            preview_h = self.px(390)
            preview_w = round(preview_h * size[0] / size[1])
        shell = self.tk.Frame(window, bg=PANEL)
        shell.pack(padx=self.px(24), pady=self.px(22))
        self.tk.Label(shell, text=title, bg=PANEL, fg=TEXT, font=self.font_title).pack(anchor='w')
        self.tk.Label(shell, text=_('Choose an image, then adjust its crop.'), bg=PANEL, fg=MUTED,
                      font=self.font_ui).pack(anchor='w', pady=(2, self.px(12)))
        canvas = self.tk.Canvas(shell, width=preview_w, height=preview_h, bg=BG, highlightthickness=2,
                                highlightbackground=GOLD_DIM, bd=0, cursor='hand2')
        canvas.pack()
        preview = {'photo': None}

        def redraw(*_args):
            canvas.delete('all')
            try:
                with Image.open(path.get()) as source:
                    crop = {'zoom': zoom.get(), 'x': focus_x.get(), 'y': focus_y.get()}
                    image = uncharted_art.crop_image(source.convert('RGB'), (preview_w, preview_h), crop)
                preview['photo'] = ImageTk.PhotoImage(image)
                canvas.create_image(0, 0, image=preview['photo'], anchor='nw')
            except (OSError, ValueError, self.tk.TclError):
                preview['photo'] = None
                canvas.create_text(preview_w // 2, preview_h // 2, text=_('Choose image'), fill=MUTED,
                                   font=self.font_ui_md)
            canvas.create_rectangle(1, 1, preview_w - 2, preview_h - 2, outline=GOLD, width=2)

        def choose(candidate=''):
            chosen = candidate or self.image_path(title, path.get())
            if chosen:
                try:
                    with Image.open(chosen) as image:
                        image.verify()
                except (OSError, ValueError) as error:
                    self.messagebox.showerror(NAME, _('This image could not be opened: {}').format(error))
                    return
                path.set(str(Path(chosen)))
                redraw()

        controls = self.tk.Frame(shell, bg=PANEL)
        controls.pack(fill='x', pady=(self.px(14), 0))
        for row, (label, variable, start, end, step) in enumerate((
                (_('Zoom'), zoom, 1.0, 3.0, 0.01), (_('Horizontal position'), focus_x, 0.0, 1.0, 0.01),
                (_('Vertical position'), focus_y, 0.0, 1.0, 0.01))):
            self.tk.Label(controls, text=label, bg=PANEL, fg=TEXT, font=self.font_ui,
                          width=20, anchor='w').grid(row=row, column=0, sticky='w', pady=2)
            scale = self.tk.Scale(controls, variable=variable, from_=start, to=end, resolution=step,
                                  orient='horizontal', showvalue=False, length=self.px(380), bg=PANEL,
                                  fg=TEXT, troughcolor=CARD_HI, activebackground=GOLD, highlightthickness=0,
                                  command=redraw)
            scale.grid(row=row, column=1, sticky='ew', pady=2)
        buttons = self.tk.Frame(shell, bg=PANEL)
        buttons.pack(fill='x', pady=(self.px(16), 0))
        self.pill(buttons, _('Choose image'), choose, background=PANEL).pack(side='left')

        def restore():
            path.set('')
            zoom.set(1.0)
            focus_x.set(0.5)
            focus_y.set(0.5)
            redraw()

        self.pill(buttons, _('Restore'), restore, kind='ghost', background=PANEL).pack(side='left', padx=(6, 0))
        self.pill(buttons, _('Cancel'), window.destroy, kind='ghost', background=PANEL).pack(side='right')

        def save():
            result['value'] = (path.get(), {'zoom': zoom.get(), 'x': focus_x.get(), 'y': focus_y.get()})
            window.destroy()

        self.pill(buttons, _('Save changes'), save, kind='primary', background=PANEL).pack(side='right', padx=(0, 6))
        canvas.bind('<Button-1>', lambda _event: choose())
        self.enable_image_drop(canvas, choose)
        for variable in (path, zoom, focus_x, focus_y):
            variable.trace_add('write', redraw)
        redraw()
        window.bind('<Escape>', lambda _event: window.destroy())
        window.wait_window()
        return result['value']

    def edit_launcher_art(self, key, title, size, crop_key, initial_path=None):
        result = self.edit_art(key, title, size, crop_key, initial_path=initial_path)
        if not result:
            return
        self.app[key], self.app.setdefault('art_crops', {})[crop_key] = result
        self.change_art()

    def configure_art(self):
        try:
            import uncharted_art
            uncharted_art.set_custom_art({
                'collection_banner.jpg': self.app.get('art_banner', ''),
                'u1.jpg': self.app.get('art_u1', ''),
                'u2.jpg': self.app.get('art_u2', ''),
                'u3.jpg': self.app.get('art_u3', ''),
            }, {
                'collection_banner.jpg': self.app.get('art_crops', {}).get('banner', {}),
                'u1.jpg': self.app.get('art_crops', {}).get('u1', {}),
                'u2.jpg': self.app.get('art_crops', {}).get('u2', {}),
                'u3.jpg': self.app.get('art_crops', {}).get('u3', {}),
            })
        except (ImportError, AttributeError):
            pass

    def quick_art(self, key, crop_key, path):
        self.edit_launcher_art(key, _('Collection banner') if key == 'art_banner' else _('Change image'),
                               (1600, 450) if key == 'art_banner' else (600, 900), crop_key, str(Path(path)))

    def change_art(self):
        self.collect()
        self.configure_art()
        self.banner_key = self.banner_scaled = None
        self.card_images = {}
        self.refresh()

    def build_play(self):
        tk, ttk = self.tk, self.ttk
        page = tk.Frame(self.content, bg=SURFACE)
        self.pages['play'] = page
        self.cards, self.card_images = {}, {}
        self.hero = tk.Canvas(page, height=self.px(260), bg=SURFACE, highlightthickness=0, bd=0)
        self.hero.pack(fill='x')
        self.hero.bind('<Configure>', self._sync_hero_height)
        self.hero.bind('<Button-1>', lambda _event: self.edit_launcher_art(
            'art_banner', _('Collection banner'), (1600, 450), 'banner'))
        self.enable_image_drop(self.hero, lambda path: self.quick_art('art_banner', 'banner', path))
        shell = ttk.Frame(page, padding=(self.px(28), self.px(14), self.px(28), self.px(12)))
        shell.pack(fill='both', expand=True)
        ttk.Label(shell, text=_('Quick settings').upper(), style='Section.TLabel').grid(
            row=0, column=0, columnspan=4, sticky='w')
        tk.Frame(shell, bg=LINE, height=1).grid(row=1, column=0, columnspan=4, sticky='we', pady=(2, 8))
        for col in (1, 3):
            shell.columnconfigure(col, weight=1)
        games = [(key, f'{_(title)}  ·  {_(subtitle)}') for key, title, subtitle, _exe in GAMES]
        ttk.Label(shell, text=_('Game'), style='Shell.TLabel').grid(
            row=2, column=0, sticky='w', pady=7, padx=(0, 12))
        self.choice(shell, 'start', games, width=34).grid(row=2, column=1, sticky='ew', padx=(0, 28))
        ttk.Label(shell, text=_('Frame rate'), style='Shell.TLabel').grid(
            row=2, column=2, sticky='w', pady=7, padx=(0, 12))
        self.choice(shell, 'frame_rate', FRAME_RATES, width=24).grid(row=2, column=3, sticky='ew')
        ttk.Label(shell, text=_('Window size'), style='Shell.TLabel').grid(
            row=3, column=0, sticky='w', pady=7, padx=(0, 12))
        self.choice(shell, 'window_size', WINDOW_SIZES, width=34).grid(row=3, column=1, sticky='ew', padx=(0, 28))
        ttk.Label(shell, text=_('Presentation'), style='Shell.TLabel').grid(
            row=3, column=2, sticky='w', pady=7, padx=(0, 12))
        self.choice(shell, 'present_mode', PRESENT_MODES, width=24).grid(row=3, column=3, sticky='ew')
        row = ttk.Frame(shell)
        row.grid(row=4, column=0, columnspan=4, sticky='ew', pady=(12, 4))
        self.toggle(row, self.var('fullscreen'), SURFACE).pack(side='left')
        ttk.Label(row, text=_('Fullscreen')).pack(side='left', padx=(8, 20))
        self.pill(row, _('Add to Steam'), self.add_to_steam, background=SURFACE, padding=(14, 6)).pack(
            side='left', padx=(0, 8))
        self.pill(row, _('Desktop shortcut'), self.shortcut, background=SURFACE, padding=(14, 6)).pack(side='left')
        self.ready = tk.Label(shell, text='', bg=SURFACE, fg=MUTED, font=self.font_ui_sm,
                              wraplength=self.px(820), justify='left')
        self.ready.grid(row=5, column=0, columnspan=4, sticky='w', pady=(8, 0))
        self.var('start').trace_add('write', lambda *_a: self.refresh())

    def fit_posters(self, _event=None):
        """Poster tiles keep the cover shape, but stay short enough that the caption is on screen."""
        sample = self.cards.get('u1')
        if sample is None:
            return
        width = sample.winfo_width()
        if width < 80:
            return
        page = self.pages.get('play')
        natural = int(round(width * 365 / 273)) + self.px(78)
        avail = natural
        if page is not None and page.winfo_height() > 240:
            # Leave the library heading, the fullscreen row, and the status line on screen.
            avail = page.winfo_height() - self.hero.winfo_height() - self.px(196)
        total = max(self.px(168), min(natural, avail))
        for card in self.cards.values():
            if int(card['height']) != total:
                card.configure(height=total)

    def _tile_content_size(self, canvas_w, canvas_h):
        """Size passed to poster_tile so the bitmap, including its shadow pad, stays inside the card."""
        inner_w = max(48, canvas_w - 8)
        inner_h = max(80, canvas_h - 8)
        while inner_w > 48 and inner_w + 2 * max(10, inner_w // 28) > canvas_w - 2:
            inner_w -= 2
        pad = max(10, inner_w // 28)
        while inner_h > 80 and inner_h + 2 * pad > canvas_h - 2:
            inner_h -= 2
        return inner_w, inner_h

    def draw_card(self, key):
        """Rounded cover tile with shadow; gold ring when selected."""
        card = self.cards[key]
        w, h = card.winfo_width(), card.winfo_height()
        if w < 48 or h < 48:
            return
        title, subtitle = next((t, sub) for k, t, sub, _e in GAMES if k == key)
        info = self.info
        present = (not info) or key in info['games']
        chosen = key == self.var('start').get()
        hot = key == self.card_hot
        inner_w, inner_h = self._tile_content_size(w, h)
        page = tuple(int(SURFACE[i:i + 2], 16) for i in (1, 3, 5))
        wanted = (inner_w, inner_h, present, chosen, hot)
        if self.card_images.get(key, (None,))[0] != wanted:
            image = None
            try:
                from PIL import ImageTk
                import uncharted_art
                scene = uncharted_art.poster_tile(key, inner_w, inner_h, title, subtitle, selected=chosen,
                                                  hover=hot and not chosen, dimmed=not present, page=page)
                image = ImageTk.PhotoImage(scene)
            except Exception:
                image = None
            self.card_images[key] = (wanted, image)
        card.delete('all')
        image = self.card_images[key][1]
        if image:
            x = max(0, (w - image.width()) // 2)
            card.create_image(x, 0, image=image, anchor='nw')
        else:
            card.create_rectangle(0, 0, w, h, fill=CARD, outline=LINE)

    def _sync_hero_height(self, _event=None):
        """Keep the header at the banner's 16:9 aspect ratio."""
        c = self.hero
        w = max(c.winfo_width(), 400)
        h = max(self.px(180), min(self.px(280), int(w * 576 / 1024)))
        if int(c['height']) != h:
            c.configure(height=h)
        self.draw_hero()

    def draw_hero(self):
        """Collection banner up top; selected game and folder status along the bottom edge."""
        c = self.hero
        c.delete('all')
        w, h = max(c.winfo_width(), 400), int(c['height'])
        start = self.var('start').get()
        title, subtitle = next((t, sub) for k, t, sub, _e in GAMES if k == start)
        game_dir = str(self.var(f'game_dir_{start}').get() or '').strip() or self.var('game_dir').get()
        key = (w, h, start, game_dir)
        if self.banner_key != key:
            self.banner_key = key
            # The collection banner when this machine has it (launcher art is not distributed),
            # otherwise the background art of the player's own dump.
            self.banner_scaled = self.photo_collection_banner(w, h) or \
                self.scaled_art(Path(game_dir or '.') / 'sce_sys' / 'pic1.png', w)
            self.cover_image = None
        if self.banner_scaled:
            c.create_image(w // 2, h // 2, image=self.banner_scaled)
        c.create_rectangle(0, h - 1, w, h, fill=GOLD_DIM, outline='')
        info = self.info
        sub = (f"{info['id']}  ·  {_('version')} {info['version']}" if info
               else _('Set your game folder on the Game page'))
        c.create_text(self.px(24), h - self.px(14), text=sub, anchor='sw', fill=GOLD,
                      font=self.font_brand_sm)
        c.create_text(w - self.px(24), h - self.px(14), text=f'{_(title)}  ·  {_(subtitle)}',
                      anchor='se', fill='#f6f1e6', font=self.font_brand_md)

    def photo_collection_banner(self, width, height):
        try:
            from PIL import ImageTk
            import uncharted_art
            page = tuple(int(BG[i:i + 2], 16) for i in (1, 3, 5))
            scene = uncharted_art.collection_banner(width, height, page)
            return ImageTk.PhotoImage(scene) if scene is not None else None
        except Exception:
            return None

    def draw_banner(self):
        self.draw_hero()

    def photo_hero(self, key, width, height):
        """Blurred cover backdrop when the dump has no pic1.png."""
        try:
            from PIL import ImageTk
            import uncharted_art
            page = tuple(int(BG[i:i + 2], 16) for i in (1, 3, 5))
            scene = uncharted_art.hero_backdrop(key, width, height, page)
            return ImageTk.PhotoImage(scene) if scene is not None else None
        except Exception:
            return None

    def photo_banner(self, key, width, height):
        return self.photo_hero(key, width, height)

    def cover_art(self, game_dir, side):
        try:
            from PIL import Image, ImageTk
            import uncharted_art
            art = uncharted_art.cover(game_dir)
            return ImageTk.PhotoImage(art.resize((side, side), Image.LANCZOS)) if art else None
        except Exception:
            return None

    def scaled_art(self, path, width):
        """The art cut to the banner, darkened (the parchment is light) and faded into the page."""
        try:
            from PIL import Image, ImageTk
            height = int(self.hero['height'])
            with Image.open(path) as image:
                scaled = image.convert('RGB').resize((width, round(image.height * width / image.width)), Image.LANCZOS)
            top = max(0, (scaled.height - height) // 10)  # pic1's figure has its face near the top
            art = scaled.crop((0, top, width, top + height))
            art = Image.blend(art, Image.new('RGB', art.size, (6, 5, 4)), 0.55)
            page = tuple(int(BG[i:i + 2], 16) for i in (1, 3, 5))
            fade = Image.linear_gradient('L').resize(art.size)
            fade = fade.point(lambda v: 0 if v < 90 else min(255, (v - 90) * 255 // 130))
            return ImageTk.PhotoImage(Image.composite(Image.new('RGB', art.size, page), art, fade))
        except (ImportError, OSError):
            return None

    def build_game(self):
        f = self.page('game', _('Game'), _('Your own decrypted dump of the collection (CUSA02343, CUSA02320, …).'))
        self.game_inner = f
        self.folder(f, 'game_dir', _('Game folder'), _('The folder with eboot.bin'),
                    _('The folder with eboot.bin, big2-ps4_Shipping.elf and big3-ps4_Shipping.elf.'),
                    on_change=self.refresh)
        self.folder(f, 'user_dir', _('Saves folder'), _('Where saves and the shader cache are kept'),
                    _('Empty: the user folder next to the launcher.'))
        self.section(f, _('Separate game folders'))
        self.note(f, _('Use these only when the games are dumped separately. Each selected folder is used '
                       'for that game; empty paths use the collection folder above.'), top=0)
        for key, title, _subtitle, _exe in GAMES:
            self.folder(f, f'game_dir_{key}', _(title), _('Choose the {} folder').format(_(title)),
                        _('Empty: use the collection folder.'), on_change=self.refresh)
        self.section(f, _('Console'))
        self.row(f, _('Language'), self.choice(f, 'language', LANGUAGES, 30),
                 _('The language the PS4 would be set to; the games use it for text and speech.'))
        name = self.ttk.Entry(f, textvariable=self.var('player_name'), width=30)
        self.row(f, _('Player name'), name, _('Shown where the game uses the PSN name.'))
        self.check(f, 'skip_friends_notice', _('Skip the friends’ stats notice'),
                   _('Continue and New Game go straight into the game. This uses a local player name; '
                     'nothing goes online.'))

    def build_display(self):
        f = self.page('graphics', _('Graphics'), _('Resolution, image quality and presentation.'))
        self.check(f, 'fullscreen', _('Fullscreen'))
        self.section(f, _('Resolution'))
        self.row(f, _('Window size'), self.choice(f, 'window_size', WINDOW_SIZES, 34),
                 _('The games render at 1920 × 1080. A larger window, or fullscreen on a 1440p or 4K '
                   'screen, gets the image upscaled to fit.'))
        self.row(f, _('Upscaling'), self.choice(f, 'scaler', SCALERS, 34),
                 _('FSR 1 keeps edges sharp when the image is enlarged; bilinear is softer.'))
        self.row(f, _('Sharpening'), self.choice(f, 'sharpening', SHARPENING, 34),
                 _('AMD RCAS after FSR 1 (only while the image is enlarged).'))
        self.section(f, _('Anti-aliasing'))
        modes = ANTI_ALIASING + ([FSR411] if fsr411_assets() else [])
        self.row(f, _('Anti-aliasing'), self.choice(f, 'anti_aliasing', modes, 34),
                 _('Temporal anti-aliasing at the games\' 1920 × 1080, with their own motion vectors: '
                   'smoother edges and less shimmering than the games\' own. DLSS needs a GeForce RTX; '
                   'FSR 4 runs best on a Radeon RX 7000/9000 or a GeForce RTX 40/50. '
                   'Intel XeSS appears when its runtime is installed.'))
        sharpness_options = list(AA_SHARPNESS)
        current_sharpness = str(self.app.get('aa_sharpness', '0.2'))
        if current_sharpness not in {value for value, _label in sharpness_options}:
            sharpness_options.append((current_sharpness, _('Custom ({})').format(current_sharpness)))
        self.row(f, _('Anti-aliasing sharpness'), self.choice(f, 'aa_sharpness', sharpness_options, 34),
                 _('Off disables sharpening. Low/Medium/High enables it for DLSS, FSR and TAA; XeSS '
                   'uses the port sharpening pass because its Vulkan API has no sharpness control.'))
        self.check(f, 'show_fps', _('Show the FPS counter'))
        self.section(f, _('Temporal stability'))
        self.check(f, 'jitter', _('Subpixel jitter'),
                   _('Used by DLSS, XeSS, FSR 3/4 and TAA. It gives temporal reconstruction fine detail; '
                     'turn it off only to compare shimmer or softness.'))
        self.check(f, 'fsr4_invert_jitter', _('Invert FSR 4 jitter sign'),
                   _('If FSR 4 makes the scene shimmer or appear to shake, toggle this and compare.'))
        self.check(f, 'dlss_xess_invert_jitter', _('Invert DLSS / XeSS jitter sign'),
                   _('Only for DLSS or XeSS shimmer/shaking. Subpixel jitter must be on for this to have an effect.'))

    def build_performance(self):
        f = self.page('performance', _('Performance'), _('Frame pacing, frame generation and speed options.'))
        self.row(f, _('Presentation'), self.choice(f, 'present_mode', PRESENT_MODES, 34),
                 _('Mailbox shows each frame as soon as it is ready without tearing; FIFO waits for the display.'))
        refresh = display_refresh_rate()
        hint = _('Gameplay keeps its normal speed at every setting; the cutscene videos always play at '
                 '60 FPS. Above your display\'s refresh rate use Mailbox or Immediate.')
        if refresh:
            hint += ' ' + _('Your display runs at {} Hz.').format(refresh)
        self.row(f, _('Frame rate'), self.choice(f, 'frame_rate', FRAME_RATES, 34), hint)
        self.row(f, _('GPU readbacks'), self.choice(f, 'readbacks', READBACKS, 34),
                 _('Relaxed is the default and keeps GPU-written geometry available to CPU readers. '
                   'Off may cause stale or broken character geometry; Precise can add synchronization stalls.'))
        self.section(f, _('Frame generation'))
        hint = _('Frames made between two of the game\'s, for smoother motion: 60 FPS shows as 120. '
                 'Use Mailbox or Immediate presentation and a display of at least that refresh rate. '
                 'Adds a little input latency; menus and cutscene videos are not generated. Use it '
                 'with the 60 or 120 FPS frame rate: above about 165 FPS it pauses.')
        if refresh:
            hint += ' ' + _('Your display runs at {} Hz.').format(refresh)
        self.row(f, _('Frame generation'), self.choice(f, 'frame_generation', FRAME_GENERATION, 34), hint)
        self.row(f, _('Multiplier'), self.choice(f, 'frame_gen_multiplier', FRAME_GEN_MULTIPLIERS, 34),
                 _('FSR 3 makes one frame (2×). DLSS makes up to three on a GeForce RTX 50 (4×), '
                   'one on an RTX 40.'))
        self.row(f, _('Low latency'), self.choice(f, 'low_latency', LOW_LATENCY, 34),
                 _('NVIDIA Reflex on GeForce cards or AMD Anti-Lag 2 on supported Radeon drivers. '
                   'It reduces input delay by timing controller reads with GPU work; it does not '
                   'increase FPS.'))

    def build_fixes(self):
        f = self.page('fixes', _('Fixes'), _('Targeted fixes for game-specific rendering and performance issues.'))
        self.note(f, _('Automatic selects each fix only for the games and hardware where it helps. '
                       'Change a setting when you see its specific problem.'), top=0)
        self.section(f, _('Visual effects'))
        self.row(f, _('Depth of field'),
                 self.choice(f, 'depth_of_field', FIX_TOGGLE, 34),
                 _('Automatic or On keeps the game’s original depth-of-field blur. Off removes it in '
                   'Uncharted 2 and 3. This choice takes effect when the game starts.'))
        self.section(f, _('Uncharted 2'))
        self.row(f, _('Exact GPU results'),
                 self.choice(f, 'u2_exact_gpu_results', FIX_TOGGLE, 34),
                 _('Reads GPU-written results back for explosions, vehicle damage and the chapter 21 convoy. '
                   'Automatic enables it for Uncharted 2; exact synchronous readback can cost speed in busy scenes.'))
        self.row(f, _('Mesh raycaster copies'),
                 self.choice(f, 'u2_mesh_raycaster_copies', FIX_TOGGLE, 34),
                 _('Copies raycaster results back after checkpoints. Automatic enables it for Uncharted 1 and 2; '
                   'it can cost FPS above 60 and is disabled for Uncharted 3.'))
        self.row(f, _('Aim and turret focus'),
                 self.choice(f, 'aim_turret_focus', FIX_TOGGLE, 34),
                 _('Reads back the tiny focus-depth result so enemies stay in focus while aiming. '
                   'Automatic enables it for Uncharted 2 and 3.'))
        self.row(f, _('Brightness flicker fix'),
                 self.choice(f, 'brightness_flicker_fix', FIX_TOGGLE, 34),
                 _('Copies small GPU results back without waiting. Fixes black or untextured weapons and stuck '
                   'brightness. Automatic enables it for Uncharted 2 and 3. Sunlight and menu exposure use a '
                   'separate game-specific shader correction.'))
        self.section(f, _('Uncharted 3'))
        self.row(f, _('Pipeline scalar-copy dispatches'),
                 self.choice(f, 'u3_scalar_copy_pipeline', FIX_TOGGLE, 34),
                 _('Queues frequent scalar-copy compute dispatches on the ordered draw recorder to avoid a '
                   'wait at every dispatch. Automatic enables this experimental option for Uncharted 3 only. '
                   'Turn it Off if characters, weapons or effects become incorrect.'))
        self.row(f, _('Sinking characters fix'),
                 self.choice(f, 'u3_sinking_fix', FIX_TOGGLE, 34),
                 _('Publishes Uncharted 3 raycaster results before characters read them. Automatic waits only for '
                   'the character raycaster copies. On also waits for all small GPU results and can lower FPS '
                   'more in busy scenes.'))
        self.section(f, _('Performance and compatibility'))
        self.row(f, _('Small video memory mode'),
                 self.choice(f, 'small_video_memory_mode', FIX_TOGGLE, 34),
                 _('Uses the lower-memory allocation path. Automatic enables it on cards up to 8 GiB; '
                   'larger cards use the faster legacy path.'))
        self.row(f, _('Idle game workers sleep'),
                 self.choice(f, 'idle_worker_sleep', FIX_TOGGLE, 34),
                 _('Lets idle game workers sleep instead of spinning. Automatic enables it on CPUs with up to '
                   '12 hardware threads; on larger CPUs it can cost about 8% in busy scenes.'))
        self.row(f, _('PS4 thread priorities'),
                 self.choice(f, 'ps4_thread_priorities', FIX_TOGGLE, 34),
                 _('Applies the priority levels used by PS4 game threads. Automatic leaves this off; '
                   'the four-core job wait fix handles the crash this setting previously worked around.'))
        self.section(f, _('Additional targeted fixes'))
        self.row(f, _('Stop the U2 convoy truck sinking after bumps'),
                 self.choice(f, 'u2_convoy_fix', FIX_TOGGLE, 34),
                 _('Masks an uninitialised animation flag in the U2 convoy bump animation. '
                   'Automatic applies it only to the supported Uncharted 2 executable.'))
        self.row(f, _('U3 weapon table synchronization'),
                 self.choice(f, 'weapon_table_sync', FIX_TOGGLE, 34),
                 _('Waits only when a weapon material-table read overlaps a queued table copy. '
                   'Automatic keeps the targeted U3 fix enabled; broader synchronization stays separate.'))

    def build_controls(self):
        f = self.game_inner
        self.section(f, _('Controls'), top=20)
        self.note(f, _('Keyboard, mouse and controller. Changes apply when the game starts.'), top=2)
        self.key_buttons = {}
        self.capturing = None
        self.section(f, _('Mouse'), top=6)
        self.check(f, 'mouse_look', _('Look around with the mouse'),
                   _('The cursor stays in the game window; hold Left Alt (or switch windows) to free it. '
                     'Insert opens the in-game settings menu.'))
        from uncharted_widgets import Slider
        self.row(f, _('Mouse sensitivity'),
                 Slider(self.tk, self.target(f), self.var('mouse_sensitivity'), 0.1, 5.0, 0.05, COLORS, self.px,
                        self.font_ui_md, width=300),
                 _('How far the camera turns for a mouse movement; 1.00 is the default.'))
        self.check(f, 'mouse_invert_y', _('Invert the mouse vertically'))

        self.section(f, _('Keyboard and mouse buttons'))
        self.note(f, _('Click a box, then press a key or a mouse button (the wheel counts too). '
                       '✕ removes a binding. Each action can have two.'), top=2)
        card = self.target(f)
        table = self.tk.Frame(card, bg=CARD)
        table.grid(row=self.next_row(card), column=0, columnspan=2, sticky='w', pady=(10, 0))
        rows = [(a, t) for a, t, _k, _p in BUTTON_ACTIONS] + [(a, t) for a, t, _k in STICK_ACTIONS]
        for r, (action, title) in enumerate(rows):
            self.ttk.Label(table, text=_(title)).grid(row=r, column=0, sticky='w', padx=(0, 24), pady=3)
            for slot in (0, 1):
                button = self.tk.Button(table, width=16, relief='flat', bg=CARD_HI, fg=TEXT,
                                        activebackground='#2a2c31', activeforeground=TEXT,
                                        font=self.font_ui, cursor='hand2', bd=0, padx=8, pady=4,
                                        command=lambda a=action, i=slot: self.capture_key(a, i))
                button.grid(row=r, column=1 + slot * 2, sticky='w', pady=3)
                clear = self.tk.Label(table, text='\ue711' if self.font_icon else '✕', bg=CARD, fg=MUTED,
                                      font=self.font_icon_sm or self.font_ui, cursor='hand2', padx=8)
                clear.grid(row=r, column=2 + slot * 2, sticky='w', padx=(2, 10))
                clear.bind('<Button-1>', lambda _e, a=action, i=slot: self.set_key(a, i, ''))
                clear.bind('<Enter>', lambda _e, w=clear: w.configure(fg=TEXT))
                clear.bind('<Leave>', lambda _e, w=clear: w.configure(fg=MUTED))
                self.key_buttons[(action, slot)] = button
        self.show_keys()
        holder = self.tk.Frame(card, bg=CARD)
        holder.grid(row=self.next_row(card), column=0, columnspan=2, sticky='w', pady=(12, 0))
        self.pill(holder, _('Default keys'), self.reset_keys).pack(side='left')

        self.section(f, _('Controller'))
        self.note(f, _('Which controller button gives each PS4 button (Xbox / PlayStation names).'), top=2)
        self.pad_vars = {}
        for action, title, _k, _p in BUTTON_ACTIONS:
            var = self.tk.StringVar(value=(self.app.get('pad_bindings') or {}).get(action, DEFAULT_PAD[action]))
            self.pad_vars[action] = var
            values = [v for v, _t in PAD_BUTTONS]
            box = self.ttk.Combobox(f, values=[_(t) for _v, t in PAD_BUTTONS], state='readonly', width=26)
            box.current(values.index(var.get()) if var.get() in values else values.index('none'))
            box.bind('<<ComboboxSelected>>', lambda _e, b=box, v=var: v.set(values[b.current()]))
            var.trace_add('write', lambda *_a, b=box, v=var: b.current(values.index(v.get())))
            self.row(f, _(title), box)
        self.check(f, 'pad_invert_y', _('Invert the right stick vertically'))
        self.section(f, _('Button pictures'))
        self.row(f, _('Show in the game'), self.choice(f, 'button_prompts', [
            ('auto', _('Automatic (follows the device you used last)')),
            ('keyboard', _('Keyboard and mouse keys')), ('xbox', _('Xbox buttons')),
            ('0', _('PlayStation buttons (the game’s own)'))], 34),
            _('Automatic follows your last input: keys/mouse, Xbox-style, or PlayStation buttons.'))
        card = self.target(f)
        holder = self.tk.Frame(card, bg=CARD)
        holder.grid(row=self.next_row(card), column=0, columnspan=2, sticky='w', pady=(12, 0))
        self.pill(holder, _('Default controller buttons'), self.reset_pad).pack(side='left')
        self.section(f, _('Vibration'))
        self.check(f, 'pad_vibration', _('Controller vibration'))
        from uncharted_widgets import Slider
        self.row(f, _('Vibration intensity'),
                 Slider(self.tk, self.target(f), self.var('pad_vibration_strength'), 0, 100, 5,
                        COLORS, self.px, self.font_ui_md, fmt='{:.0f}%', width=300))

    def key_list(self, action):
        value = (self.app.get('key_bindings') or {}).get(action, DEFAULT_KEYS[action])
        parts = (value.split('|') + ['', ''])[:2]
        return [p.strip() for p in parts]

    def show_keys(self):
        for (action, slot), button in self.key_buttons.items():
            if self.capturing == (action, slot):
                button.configure(text=_('Press a key…'), bg=GOLD, fg='#141008')
            else:
                name = self.key_list(action)[slot]
                button.configure(text=name or '—', bg=CARD_HI, fg=TEXT if name else MUTED)

    def set_key(self, action, slot, name):
        keys = self.key_list(action)
        keys[slot] = name
        if name:  # one binding per key: taken from the action that had it
            bindings = dict(self.app.get('key_bindings') or {})
            for other in DEFAULT_KEYS:
                if other == action:
                    continue
                others = self.key_list(other)
                if name in others:
                    others = ['' if k == name else k for k in others]
                    bindings[other] = '|'.join(others).strip('|') if any(others) else ''
            self.app['key_bindings'] = bindings
        if not keys[0] and keys[1]:
            keys = [keys[1], '']
        bindings = dict(self.app.get('key_bindings') or {})
        bindings[action] = '|'.join(k for k in keys if k)
        self.app['key_bindings'] = bindings
        self.capturing = None
        self.release_capture()
        self.show_keys()

    def capture_key(self, action, slot):
        self.release_capture()
        self.capturing = (action, slot)
        self.show_keys()
        # The click that opened the capture must not be taken as the binding.
        self.root.after(200, self.arm_capture)

    def arm_capture(self):
        if not self.capturing:
            return
        self.root.bind_all('<KeyPress>', self.captured_key)
        self.root.bind_all('<ButtonPress>', self.captured_button)

    def release_capture(self):
        for sequence in ('<KeyPress>', '<ButtonPress>'):
            self.root.unbind_all(sequence)

    def captured_key(self, event):
        sym = event.keysym
        if sym in RESERVED_KEYS:
            self.status.configure(text=_(RESERVED_KEYS[sym]), fg=GOLD)
            return 'break'
        name = TK_KEYS.get(sym)
        if not name and len(sym) == 1 and sym.isalnum():
            name = sym.upper()
        if not name and sym.startswith('F') and sym[1:].isdigit():
            name = sym
        if not name and sym.startswith('KP_') and sym[3:].isdigit():
            name = f'Keypad {sym[3:]}'
        if name:
            self.set_key(*self.capturing, name)
        return 'break'

    def captured_button(self, event):
        name = {1: 'Mouse Left', 2: 'Mouse Middle', 3: 'Mouse Right', 4: 'Mouse 4', 5: 'Mouse 5'}.get(event.num)
        if name:
            self.set_key(*self.capturing, name)
        return 'break'

    def captured_wheel(self, event):
        self.set_key(*self.capturing, 'Wheel Up' if event.delta > 0 else 'Wheel Down')
        return 'break'

    def reset_keys(self):
        self.app['key_bindings'] = {}
        self.capturing = None
        self.release_capture()
        self.show_keys()

    def reset_pad(self):
        for action, var in self.pad_vars.items():
            var.set(DEFAULT_PAD[action])

    def build_advanced(self):
        f = self.page('advanced', _('Advanced'), _('Maintenance and options for testing.'))
        self.section(f, _('Launcher language'), top=2)
        language = self.choice(f, 'ui_language', uncharted_i18n.LANGUAGES, 24)
        self.row(f, _('Interface language'), language,
                 _('This changes only the launcher. The game language is selected on the Game page.'))
        self.var('ui_language').trace_add('write', lambda *_args: self.root.after_idle(self.change_ui_language))
        self.check(f, 'close_on_play', _('Close the launcher when the game starts'))
        extra = self.ttk.Entry(f, textvariable=self.var('extra_env'), width=60)
        self.row(f, _('Environment'), extra, _('Extra variables for the game, NAME=value separated by spaces.'))
        self.section(f, _('Uncharted 2 and 3 image quality'))
        self.check(f, 'full_res_textures', _('Full resolution textures'),
                   _('Keeps the game’s full-size textures instead of streaming lower-resolution versions first. '
                     'Uses more video memory and may cost about 1% performance. Requires update 1.02.'))
        self.check(f, 'hires_shadows', _('Hi-res lamp and flashlight shadows'),
                   _('Uses the game’s larger local shadow map for lamps and the flashlight. Sharper edges; '
                     'requires update 1.02.'))
        self.section(f, _('Texture flicker A/B tests'))
        self.check(f, 'disable_gpu_texture_alias_refresh',
                   _('Disable GPU buffer-to-texture refresh (test)'),
                   _('Temporarily bypasses GPU-write texture alias refresh to compare flicker. '
                     'Default is enabled; disabling it can leave cached textures stale.'))
        self.check(f, 'disable_transition_cleanup',
                   _('Disable scene-transition texture cleanup (test)'),
                   _('Temporarily keeps cached scene images across transitions to compare flicker. '
                     'Default cleanup is enabled; disabling it can retain old scene resources.'))
        self.section(f, _('Shader cache'))
        self.note(f, _('Compiled shaders are kept so the game does not stutter again. Clear the cache only '
                       'when the picture is broken after an update.'), top=2)
        card = self.target(f)
        holder = self.tk.Frame(card, bg=CARD)
        holder.grid(row=self.next_row(card), column=0, columnspan=2, sticky='w', pady=(12, 0))
        self.pill(holder, _('Clear shader cache'), self.clear_cache).pack(side='left')
        self.pill(holder, _('Open the saves folder'),
                  lambda: self.open_path(self.var('user_dir').get(), 'user_dir')).pack(side='left', padx=(8, 0))
        self.section(f, _('Diagnostics'))
        self.note(f, _('Runtime output and errors are available in the log.'), top=2)
        self.check(f, 'frame_stats', _('Detailed frame diagnostics'),
                   _('Logs renderer, draw preparation, and wait timing for troubleshooting stutter. Adds diagnostic work.'))
        holder = self.tk.Frame(self.target(f), bg=CARD)
        holder.grid(row=self.next_row(self.target(f)), column=0, columnspan=2, sticky='w', pady=(12, 0))
        self.pill(holder, _('Open log'), lambda: self.show('log')).pack(side='left')
        self.section(f, _('Launcher appearance'))
        self.row(f, _('Desktop shortcut name'), self.ttk.Entry(f, textvariable=self.var('shortcut_name'), width=44),
                 _('Changes the name of the shortcut created from Home.'))

        def choose_image(variable, title):
            chosen = self.image_path(title, variable.get())
            if chosen:
                variable.set(chosen)

        icon_row = self.tk.Frame(self.target(f), bg=CARD)
        self.ttk.Entry(icon_row, textvariable=self.var('shortcut_icon'), width=44).pack(side='left')
        self.pill(icon_row, _('Choose…'), lambda: choose_image(self.var('shortcut_icon'), _('Shortcut icon')),
                  padding=(12, 6)).pack(side='left', padx=(8, 0))
        self.pill(icon_row, _('Clear'), lambda: self.var('shortcut_icon').set(''), kind='ghost',
                  padding=(12, 6)).pack(side='left', padx=(6, 0))
        self.row(f, _('Shortcut icon'), icon_row, _('Optional PNG, JPEG, WebP, or ICO file.'))

        art_row = self.tk.Frame(self.target(f), bg=CARD)
        self.ttk.Entry(art_row, textvariable=self.var('steam_art'), width=44).pack(side='left')
        self.pill(art_row, _('Choose…'), lambda: choose_image(self.var('steam_art'), _('Steam library image')),
                  padding=(12, 6)).pack(side='left', padx=(8, 0))
        self.pill(art_row, _('Clear'), lambda: self.var('steam_art').set(''), kind='ghost',
                  padding=(12, 6)).pack(side='left', padx=(6, 0))
        self.row(f, _('Steam library artwork'), art_row,
                 _('Optional image for the Steam cover and header; empty uses your game dump art.'))
        self.section(f, _('Credits'))
        self.note(f, _('Customized by Manohar Padul (Mindro). The Windows port is based on SuperMedo’s '
                       'Uncharted PC project; third-party notices are in the bundled licenses.'), top=2)

    def build_cheats(self):
        f = self.page('cheats', _('Cheats'),
                      _('Optional health and ammunition cheats. Changes apply the next time the game starts.'))
        self.note(f, _('Cheats are applied only to known, verified game builds. Other versions are left untouched.'),
                  top=2)
        for game, title, subtitle, _exe in GAMES:
            self.section(f, f'{title} · {subtitle}')
            self.check(f, f'{game}_infinite_health', _('Infinite Health'))
            self.check(f, f'{game}_infinite_ammo', _('Infinite Ammo'))

    def build_trophies(self):
        tk = self.tk
        f = self.page('trophies', _('Trophies'),
                      _('The games’ trophy lists and locally earned progress.'))
        self.trophy_game = self.app.get('trophy_game', 'u1')
        if self.trophy_game not in {g[0] for g in GAMES}:
            self.trophy_game = GAMES[0][0]
        self.trophy_filter = 'all'
        self.trophy_icons, self.trophy_state, self.trophy_info = {}, None, {}
        self.trophy_source = None
        bar = tk.Frame(f, bg=SURFACE)
        bar.grid(row=self.next_row(f), column=0, columnspan=2, sticky='we', pady=(0, self.px(10)))
        self.trophy_tabs = {}
        for key, title, _sub, _exe in GAMES:
            button = self.pill(bar, title, lambda k=key: self.set_trophy_game(k), background=SURFACE,
                               padding=(16, 7))
            button.pack(side='left', padx=(0, 8))
            self.trophy_tabs[key] = button
        self.trophy_filters = {}
        for name, title in (('locked', _('Locked')), ('earned', _('Earned')), ('all', _('All'))):
            button = self.pill(bar, title, lambda n=name: self.set_trophy_filter(n), background=SURFACE,
                               padding=(14, 7))
            button.pack(side='right', padx=(8, 0))
            self.trophy_filters[name] = button
        self.trophy_summary = tk.Label(f, text='', bg=SURFACE, fg=MUTED, font=self.font_ui, anchor='w',
                                       justify='left')
        self.trophy_summary.grid(row=self.next_row(f), column=0, columnspan=2, sticky='we', pady=(0, self.px(10)))
        self.trophy_body = tk.Frame(f, bg=SURFACE)
        self.trophy_body.grid(row=self.next_row(f), column=0, columnspan=2, sticky='we')
        self.root.after(1500, self.poll_trophies)

    def trophy_user_dir(self):
        return Path(self.var('user_dir').get().strip() or DATA_DIR / 'user')

    def trophy_info_for(self, key):
        game_dir = game_folder({
            'game_dir': self.var('game_dir').get(),
            **{f'game_dir_{game}': self.var(f'game_dir_{game}').get() for game, *_rest in GAMES},
        }, key)
        if not game_dir:
            return None
        folder = Path(game_dir)
        own = bool(self.var(f'game_dir_{key}').get().strip())
        executable = next(exe for k, _title, _subtitle, exe in GAMES if k == key)
        out = DATA_DIR / 'out' / Path(executable).stem.split('-')[0] / 'trophy'
        language = str(self.var('language').get() or '1')
        try:
            trophies.prepare(folder, key, out, int(language) if language.isdigit() else 1, own)
        except Exception:
            return None
        info = trophies.read_cache(out)
        if info:
            info['folder'] = out
        return info

    def trophy_icon(self, info, number, size, earned):
        key = (info['npcommid'], number, size, earned)
        if key not in self.trophy_icons:
            image = None
            try:
                from PIL import Image, ImageEnhance, ImageTk
                with Image.open(info['folder'] / f'TROP{number:03d}.PNG') as source:
                    icon = source.convert('RGBA').resize((size, size), Image.LANCZOS)
                if not earned:
                    icon = ImageEnhance.Brightness(ImageEnhance.Color(icon).enhance(0.15)).enhance(0.55)
                image = ImageTk.PhotoImage(icon)
            except (ImportError, OSError):
                pass
            self.trophy_icons[key] = image
        return self.trophy_icons[key]

    @staticmethod
    def mark_pill(button, active):
        kind = 'primary' if active else 'secondary'
        if button.kind != kind:
            button.kind = kind
            button.draw()

    def set_trophy_game(self, key):
        self.trophy_game, self.trophy_state = key, None
        self.app['trophy_game'] = key
        self.render_trophies()

    def set_trophy_filter(self, name):
        self.trophy_filter, self.trophy_state = name, None
        self.render_trophies()

    def render_trophies(self, force=False):
        key = self.trophy_game
        source = (self.var('game_dir').get().strip(), self.var(f'game_dir_{key}').get().strip(),
                  self.var('language').get())
        if source != self.trophy_source:
            self.trophy_source = source
            self.trophy_info.clear()
            self.trophy_state = None
        info = self.trophy_info.get(key)
        if info is None or force:
            info = self.trophy_info[key] = self.trophy_info_for(key) or False
        unlocked = trophies.read_unlocks(self.trophy_user_dir(), info['npcommid']) if info else {}
        state = (key, self.trophy_filter, tuple(sorted(unlocked.items())), bool(info))
        for game, button in self.trophy_tabs.items():
            self.mark_pill(button, game == key)
        for name, button in self.trophy_filters.items():
            self.mark_pill(button, name == self.trophy_filter)
        if state == self.trophy_state:
            return
        self.trophy_state = state
        for child in self.trophy_body.winfo_children():
            child.destroy()
        if not info:
            self.trophy_summary.configure(text='')
            self.note(self.trophy_body, _('No trophy pack was found for this game folder.'), top=8)
            return
        progress = trophies.progress(info, unlocked)
        grades = '   '.join(f"{_(trophies.GRADE_NAMES[g])} {progress['earned'][g]}/{progress['total'][g]}"
                            for g in 'PGSB' if progress['total'][g])
        self.trophy_summary.configure(
            text=f"{info['title']}\n{progress['count']} of {len(info['trophies'])} earned · "
                 f"{progress['percent']}%   ·   {grades}")
        shown, size = 0, self.px(52)
        for number, grade, hidden, name, detail in info['trophies']:
            when = unlocked.get(number)
            if self.trophy_filter == 'earned' and when is None or self.trophy_filter == 'locked' and when is not None:
                continue
            shown += 1
            if hidden and when is None:
                name, detail = _('Hidden trophy'), _('Keep playing to find out how to earn it.')
            card = self.tk.Frame(self.trophy_body, bg=CARD, highlightthickness=1, highlightbackground=LINE)
            card.pack(fill='x', pady=(0, 6))
            icon = self.trophy_icon(info, number, size, when is not None)
            if icon:
                self.tk.Label(card, image=icon, bg=CARD).pack(side='left', padx=(10, 12), pady=8)
            side = self.tk.Frame(card, bg=CARD)
            side.pack(side='right', padx=(10, 16))
            color = TROPHY_COLORS.get(grade, MUTED) if when is not None else MUTED
            self.tk.Label(side, text=_(trophies.GRADE_NAMES.get(grade, 'Bronze')), bg=CARD, fg=color,
                          font=('Segoe UI Semibold', 9)).pack(anchor='e')
            date = time.strftime('%d %b %Y', time.localtime(when)) if when is not None else _('Locked')
            self.tk.Label(side, text=date, bg=CARD, fg=MUTED, font=self.font_ui_sm).pack(anchor='e', pady=(2, 0))
            middle = self.tk.Frame(card, bg=CARD)
            middle.pack(side='left', fill='x', expand=True, pady=8)
            self.tk.Label(middle, text=name, bg=CARD, fg=TEXT if when is not None else MUTED,
                          anchor='w', font=self.font_ui_md).pack(anchor='w')
            self.tk.Label(middle, text=detail, bg=CARD, fg=MUTED, font=self.font_ui_sm, justify='left',
                          anchor='w', wraplength=self.px(520)).pack(anchor='w', pady=(1, 0))
        if not shown:
            self.note(self.trophy_body, _('Nothing matches this filter.'), top=8)

    def poll_trophies(self):
        if self.current_page == 'trophies':
            try:
                self.render_trophies()
            except Exception:
                pass
        self.root.after(1500, self.poll_trophies)

    def change_ui_language(self):
        global UI_LANGUAGE
        selected = self.var('ui_language').get()
        language = uncharted_i18n.language_code(selected)
        if language == UI_LANGUAGE:
            return
        page = self.current_page or 'play'
        self.collect()
        UI_LANGUAGE = language
        self.release_capture()
        self.root.unbind_all('<MouseWheel>')
        self.root.unbind_class('TCombobox', '<MouseWheel>')
        for child in self.root.winfo_children():
            child.destroy()
        self.vars = {}
        self.build()
        self.show(page)
        self.refresh()
        if self.process:
            self.play_button.configure(state='disabled')
            self.stop_button.configure(state='normal')

    def build_log(self):
        tk = self.tk
        page = tk.Frame(self.content, bg=SURFACE)
        self.pages['log'] = page
        shell = tk.Frame(page, bg=SURFACE)
        shell.pack(fill='both', expand=True, padx=self.px(18), pady=(self.px(14), self.px(14)))
        head = tk.Frame(shell, bg=SURFACE)
        head.pack(fill='x', padx=self.px(26), pady=(self.px(18), self.px(14)))
        tk.Label(head, text=_('Log'), bg=SURFACE, fg=TEXT, font=self.font_title).pack(side='left')
        self.pill(head, _('Back to Advanced'), lambda: self.show('advanced'), background=SURFACE,
                  padding=(12, 6)).pack(side='right', padx=(8, 0))
        self.pill(head, _('Copy'), self.copy_log, background=SURFACE, padding=(16, 6)).pack(side='right')
        body = tk.Frame(shell, bg=SURFACE)
        body.pack(fill='both', expand=True, padx=self.px(26), pady=(0, self.px(8)))
        self.log = tk.Text(body, bg=CARD, fg='#d9d4ca', insertbackground=TEXT, font=('Cascadia Mono', 9), wrap='none',
                           relief='flat', state='disabled', highlightbackground=LINE, highlightthickness=1,
                           padx=self.px(12), pady=self.px(10))
        bar = self.ttk.Scrollbar(body, orient='vertical', command=self.log.yview)
        self.log.configure(yscrollcommand=bar.set)
        bar.pack(side='right', fill='y')
        self.log.pack(fill='both', expand=True)

    def refresh(self):
        """Game cards, the ready line and the status for the current choices."""
        start = self.var('start').get()
        selected_folder = game_folder({
            'game_dir': self.var('game_dir').get(),
            **{f'game_dir_{key}': self.var(f'game_dir_{key}').get() for key, *_rest in GAMES},
        }, start)
        separate = bool(self.var(f'game_dir_{start}').get().strip())
        selected = game_info(selected_folder, start if separate else None) if selected_folder else None
        self.info = selected_game_info({
            'game_dir': self.var('game_dir').get(),
            **{f'game_dir_{key}': self.var(f'game_dir_{key}').get() for key, *_rest in GAMES},
        }, start)
        info = self.info
        for key in getattr(self, 'cards', {}):
            self.draw_card(key)
        if not selected:
            ready = _('Choose the game folder (the one with eboot.bin) on the Game page.')
        else:
            missing = [title for key, title, _s, _e in GAMES if key not in available_games({
                'game_dir': self.var('game_dir').get(),
                **{f'game_dir_{game}': self.var(f'game_dir_{game}').get() for game, *_rest in GAMES},
            })]
            ready = f"{selected['title']} · {selected['id']} · {_('version')} {selected['version']}"
            if missing:
                ready += '\n' + _('Not in this folder: ') + ', '.join(missing)
        self.ready.configure(text=ready)
        if not self.process:
            title = next(t for k, t, _s, _e in GAMES if k == start)
            self.status.configure(text=_('Ready: {}').format(title) if selected and start in selected['games']
                                  else _('No game folder yet.'),
                                  fg=MUTED)
        self.draw_hero()

    # ---- actions -----------------------------------------------------------------------------
    def collect(self):
        for key, v in self.vars.items():
            self.app[key] = v.get()
        if getattr(self, 'pad_vars', None):
            self.app['pad_bindings'] = {a: v.get() for a, v in self.pad_vars.items()}
        ini_values = read_ini_values()
        ini_updates = {}

        def ini_value(field, selected):
            if field == 'depth_of_field' and selected == 'auto':
                return '1'  # Automatic preserves the game's original DoF setting.
            if field in {'show_fps', 'jitter', 'fsr4_invert_jitter', 'dlss_xess_invert_jitter'}:
                return '1' if selected else '0'
            return str(selected)

        for field, key in SHARED_INI_FIELDS.items():
            selected = self.app[field]
            if selected != self.shared_ini_baseline.get(field):
                # The user changed this setting in the launcher since the previous Play/save.
                ini_updates[key] = ini_value(field, selected)
            elif key in ini_values:
                # The game/overlay may have changed it while this launcher stayed open.
                synced_values = {key: ini_values[key]}
                if field == 'aa_sharpness' and 'sharpen' in ini_values:
                    synced_values['sharpen'] = ini_values['sharpen']
                apply_ini_settings(self.app, synced_values)
                selected = self.app[field]
                if field in self.vars:
                    self.vars[field].set(selected)
            else:
                # Seed a missing key from the current launcher choice so future in-game edits
                # and subsequent launches have one persistent value to share.
                ini_updates[key] = ini_value(field, selected)
            self.shared_ini_baseline[field] = selected
        temporal_modes = {'taa', 'fsr3', 'fsr4', 'fsr411', 'dlss', 'xess'}
        try:
            selected_sharpness = float(self.app.get('aa_sharpness') or 0)
        except (TypeError, ValueError):
            selected_sharpness = 0.0
        ini_updates['sharpen'] = (
            '1' if self.app.get('anti_aliasing') in temporal_modes and selected_sharpness > 0 else '0')
        write_ini_values(ini_updates)
        CONFIG_DIR.mkdir(parents=True, exist_ok=True)
        CONFIG_FILE.write_text(json.dumps(self.app, indent=2) + '\n', encoding='utf-8')

    def play(self):
        if self.process:
            return
        self.collect()
        selected_folder = game_folder(self.app, self.app['start'])
        has_separate = bool(str(self.app.get(f"game_dir_{self.app['start']}", '') or '').strip())
        info = game_info(selected_folder, self.app['start'] if has_separate else None)
        if not info:
            self.messagebox.showerror(NAME, _('Choose the game folder with eboot.bin.'))
            self.show('game')
            return
        if self.app['start'] not in info['games']:
            self.messagebox.showerror(NAME, _('This game is not in the chosen folder.'))
            return
        self.set_log('')
        try:
            self.process = subprocess.Popen(run_command(), cwd=PORT_DIR, env=game_environment(self.app),
                                            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                            stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        except OSError as error:
            self.append(_('Could not start: {}').format(error) + '\n')
            self.process = None
            return
        self.job = GameJob(self.process)
        self.entered, self.last_problem, self.stopping = False, '', False
        threading.Thread(target=self.read_output, args=(self.process,), daemon=True).start()
        self.play_button.configure(state='disabled')
        self.stop_button.configure(state='normal')
        self.status.configure(text=_('Preparing the game; it opens in its own window…'), fg=GOLD)
        if self.app.get('close_on_play'):
            self.root.after(5000, self.root.destroy)

    def read_output(self, process):
        """Helper thread: the game's output to the Log page and to <saves folder>/last_run.log."""
        log = None
        try:
            log_dir = Path(self.app.get('user_dir') or DATA_DIR / 'user')
            log_dir.mkdir(parents=True, exist_ok=True)
            log = open(log_dir / 'last_run.log', 'w', encoding='utf-8', buffering=1)
        except OSError:
            pass
        for raw in iter(process.stdout.readline, b''):
            text = raw.decode('utf-8', errors='replace')
            self.output.put(text)
            if log:
                log.write(text.replace('\r\n', '\n'))
        if log:
            log.close()
        self.output.put((process.wait(),))

    def drain_output(self):
        while not self.ui_calls.empty():
            self.ui_calls.get_nowait()()
        try:
            for _i in range(500):
                item = self.output.get_nowait()
                if isinstance(item, tuple):
                    code = item[0]
                    self.append(_('\n— the game exited (code {}) —\n').format(code))
                    self.process = None
                    if self.job:
                        self.job.close()
                    self.play_button.configure(state='normal')
                    self.stop_button.configure(state='disabled')
                    self.refresh()
                    # It failed to start or crashed (not Stop, not closing the window): say why.
                    if not self.stopping and (code != 0 or not self.entered):
                        reason = self.last_problem or _('see the Log page')
                        self.status.configure(text=_('The game stopped: {}').format(reason[:110]),
                                              fg='#e07a4f')
                        self.show('log')
                else:
                    stripped = item.strip()
                    if stripped.startswith(('STOP:', 'ERROR', 'GPU crash: the', 'Fault:')) or \
                            ('failed' in stripped and not stripped.startswith('GPU [')) or \
                            stripped.startswith(('No eboot.bin', 'Set BB_GAME_DIR', 'uncharted-runtime.exe not found')):
                        if not self.last_problem or stripped.startswith(('STOP:', 'GPU crash')):
                            self.last_problem = stripped
                    if 'Entering original x86-64 code' in item:
                        self.entered = True
                        self.status.configure(text=_('The game is running.'), fg=GOLD)
                    elif item.startswith('Switching to '):
                        self.status.configure(text=_('Starting the next game of the collection…'), fg=GOLD)
                    self.append(item)
        except queue.Empty:
            pass
        self.root.after(100, self.drain_output)

    def stop(self):
        if self.job:
            self.stopping = True
            self.job.terminate()

    def append(self, text):
        self.log.configure(state='normal')
        self.log.insert('end', text)
        lines = int(self.log.index('end-1c').split('.')[0])
        if lines > MAX_LOG_LINES:
            self.log.delete('1.0', f'{lines - MAX_LOG_LINES}.0')
        self.log.see('end')
        self.log.configure(state='disabled')

    def set_log(self, text):
        self.log.configure(state='normal')
        self.log.delete('1.0', 'end')
        self.log.insert('end', text)
        self.log.configure(state='disabled')

    def copy_log(self):
        self.root.clipboard_clear()
        self.root.clipboard_append(self.log.get('1.0', 'end'))

    def open_path(self, path, key=None):
        if key == 'user_dir' and not path:
            path = DATA_DIR / 'user'
        path = Path(path or DATA_DIR)
        if not path.exists():
            path.mkdir(parents=True, exist_ok=True)
        os.startfile(str(path))

    def clear_cache(self):
        if self.process:
            return
        shutil.rmtree(Path(self.app['user_dir'] or DATA_DIR / 'user') / 'cache', ignore_errors=True)
        self.messagebox.showinfo(NAME, _('Shader cache cleared. The next start stutters for a while as it is rebuilt.'))

    def shortcut(self):
        """Create the configured desktop shortcut."""
        self.collect()
        if FROZEN:
            target, arguments, icon = sys.executable, '', f'{sys.executable},0'
        else:
            pythonw = Path(sys.executable).with_name('pythonw.exe')
            target = str(pythonw if pythonw.exists() else sys.executable)
            arguments, icon = Path(__file__).resolve(), PORT_DIR / 'launcher' / 'uncharted.ico'
        custom_icon = self.app.get('shortcut_icon', '')
        if custom_icon:
            try:
                from PIL import Image
                CONFIG_DIR.mkdir(parents=True, exist_ok=True)
                icon = CONFIG_DIR / 'custom-shortcut.ico'
                with Image.open(custom_icon) as image:
                    image.convert('RGBA').save(icon, sizes=[(16, 16), (32, 32), (48, 48), (256, 256)])
            except OSError as error:
                self.messagebox.showerror(NAME, _('This image could not be opened: {}').format(error))
                return
        name = re.sub(r'[<>:"/\\|?*]', '', self.app.get('shortcut_name', '')).strip() or NAME
        ps = lambda value: "'" + str(value).replace("'", "''") + "'"
        script = ('$desktop=[Environment]::GetFolderPath("Desktop");'
                  f'$s=(New-Object -ComObject WScript.Shell).CreateShortcut($desktop+{ps(chr(92) + name + ".lnk")});'
                  f'$s.TargetPath={ps(target)};$s.WorkingDirectory={ps(PORT_DIR)};$s.IconLocation={ps(icon)};'
                  + (f'$s.Arguments={ps(chr(34) + str(arguments) + chr(34))};' if arguments else '') + '$s.Save()')
        result = subprocess.run(['powershell', '-NoProfile', '-Command', script], capture_output=True,
                                creationflags=NO_WINDOW)
        if result.returncode == 0:
            self.messagebox.showinfo(NAME, _('Shortcut created on the desktop.'))
        else:
            self.messagebox.showerror(NAME, result.stderr.decode(errors='replace')[:400])

    def add_to_steam(self):
        """The collection in the Steam library (a non-Steam game that starts Uncharted.exe --play)."""
        import uncharted_steam
        steam = uncharted_steam.steam_folder()
        configs = uncharted_steam.user_configs(steam) if steam else []
        if not configs:
            self.messagebox.showerror(NAME, _('Steam was not found on this PC (or nobody has signed in to it yet).'))
            return
        if FROZEN:
            exe, options = Path(sys.executable), '--play'
        else:
            pythonw = Path(sys.executable).with_name('pythonw.exe')
            exe, options = (pythonw if pythonw.exists() else Path(sys.executable)), f'"{Path(__file__).resolve()}" --play'
        self.collect()
        restart = False
        if uncharted_steam.steam_running():
            if not self.messagebox.askyesno(NAME, _('Steam has to close while the game is added; it starts '
                                                    'again afterwards. Close Steam now?')):
                return
            subprocess.Popen([str(steam / 'steam.exe'), '-shutdown'], creationflags=NO_WINDOW)
            for _i in range(60):
                time.sleep(0.5)
                if not uncharted_steam.steam_running():
                    break
            else:
                self.messagebox.showerror(NAME, _('Steam did not close. Close it yourself and try again.'))
                return
            time.sleep(1)
            restart = True
        title = 'Uncharted: The Nathan Drake Collection'
        try:
            for config in configs:
                uncharted_steam.add_shortcut(config / 'shortcuts.vdf', title, str(exe), str(PORT_DIR), str(exe), options)
                # Library pictures (cover, header, hero) from the box art of the player's game folder.
                try:
                    import uncharted_art
                    uncharted_art.steam_artwork(
                        self.app['game_dir'], config / 'grid',
                        uncharted_steam.shortcut_id(f'"{exe}"', title), self.app.get('steam_art', ''), {
                            name: self.app.get('art_crops', {}).get(f'steam_{name}', {})
                            for name in ('portrait', 'header', 'hero')})
                except Exception:  # pictures are a nicety: the shortcut works without them
                    pass
        except (OSError, ValueError) as error:
            self.messagebox.showerror(NAME, _('Could not add the game to Steam: {}').format(error))
            return
        if restart:
            os.startfile('steam://open/games')
        self.messagebox.showinfo(NAME, _('The collection is in your Steam library. It starts with the settings '
                                         'saved in this launcher.'))

    def close(self):
        try:
            self.collect()
        except Exception:  # never keep the window open over a settings problem
            pass
        self.root.destroy()


class GameJob:
    """A Windows job holding run.py and everything it starts (the game, the next game of the
    collection, an in-game restart), so Stop ends all of them."""

    def __init__(self, process):
        kernel32 = ctypes.windll.kernel32
        kernel32.CreateJobObjectW.restype = ctypes.c_void_p
        self.handle = kernel32.CreateJobObjectW(None, None)
        if self.handle:
            kernel32.AssignProcessToJobObject(ctypes.c_void_p(self.handle), ctypes.c_void_p(int(process._handle)))

    def terminate(self):
        if self.handle:
            ctypes.windll.kernel32.TerminateJobObject(ctypes.c_void_p(self.handle), 1)

    def close(self):
        if self.handle:
            ctypes.windll.kernel32.CloseHandle(ctypes.c_void_p(self.handle))
            self.handle = None


def play_without_window(settings):
    """--play: the game with the saved settings (shortcuts, Steam); output to the console when
    there is one and to <saves folder>/last_run.log."""
    attach_stdio()
    log_dir = Path(settings.get('user_dir') or DATA_DIR / 'user')
    log_dir.mkdir(parents=True, exist_ok=True)
    with open(log_dir / 'last_run.log', 'w', encoding='utf-8', buffering=1) as log:
        process = subprocess.Popen(run_command(), cwd=PORT_DIR, env=game_environment(settings),
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        for raw in iter(process.stdout.readline, b''):
            text = raw.decode('utf-8', errors='replace')
            log.write(text)
            try:
                sys.stdout.write(text)
            except (OSError, ValueError):
                pass
        return process.wait()


def main():
    args = sys.argv[1:]
    if args and args[0] in ('--run', '--script'):
        sys.exit(run_role(args))
    saved_settings = load_json(CONFIG_FILE, {})
    settings = {**APP_DEFAULTS, **saved_settings}
    if 'brightness_flicker_fix' not in saved_settings and 'small_buffer_readback' in saved_settings:
        settings['brightness_flicker_fix'] = saved_settings['small_buffer_readback']
    start_folder = game_folder(settings, settings.get('start', 'u1'))
    if '--play' in args and start_folder and game_info(
            start_folder, settings.get('start') if settings.get(f"game_dir_{settings.get('start')}") else None):
        sys.exit(play_without_window(settings))
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except (AttributeError, OSError):
        pass
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
    root = tk.Tk()
    Launcher(root, tk, ttk, filedialog, messagebox)
    root.mainloop()


if __name__ == '__main__':
    main()
