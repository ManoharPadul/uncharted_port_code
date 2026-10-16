import importlib.util
import os
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('uncharted_launcher_settings', ROOT / 'launcher' / 'uncharted_launcher.py')
LAUNCHER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(LAUNCHER)


class SharedSettingsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.path = Path(self.temp.name) / 'uncharted.ini'
        self.previous = os.environ.get('UNCHARTED_CONFIG')
        os.environ['UNCHARTED_CONFIG'] = str(self.path)

    def tearDown(self):
        if self.previous is None:
            os.environ.pop('UNCHARTED_CONFIG', None)
        else:
            os.environ['UNCHARTED_CONFIG'] = self.previous
        self.temp.cleanup()

    def test_in_game_settings_win_over_stale_launcher_profile(self):
        self.path.write_text(
            'upscaler=fsr4\nsharpness=0.30\nframe_gen=dlss\n'
            'frame_gen_multiplier=4\nshow_fps=1\neffect_dof=0\n',
            encoding='utf-8')
        settings = dict(LAUNCHER.APP_DEFAULTS, anti_aliasing='off', aa_sharpness='0.2',
                        frame_generation='off', frame_gen_multiplier='2', show_fps=False)

        LAUNCHER.apply_ini_settings(settings)

        self.assertEqual(settings['anti_aliasing'], 'fsr4')
        self.assertEqual(settings['aa_sharpness'], '0.3')
        self.assertEqual(settings['frame_generation'], 'dlss')
        self.assertEqual(settings['frame_gen_multiplier'], '4')
        self.assertTrue(settings['show_fps'])

        original_writer = LAUNCHER.write_input_ini
        LAUNCHER.write_input_ini = lambda _settings: self.path.parent / 'input.ini'
        try:
            env = LAUNCHER.game_environment(settings)
        finally:
            LAUNCHER.write_input_ini = original_writer
        self.assertEqual(env['BB_UPSCALER'], 'fsr4')
        self.assertEqual(env['BB_FSR_SHARPNESS'], '0.3')
        self.assertEqual(env['BB_FRAME_GEN'], 'dlss')
        self.assertEqual(env['BB_FRAME_GEN_MULTIPLIER'], '4')

    def test_settings_written_by_launcher_replace_duplicate_keys_only(self):
        self.path.write_text('# keep this\nupscaler=off\neffect_dof=0\nupscaler=taa\n',
                             encoding='utf-8')

        LAUNCHER.write_ini_values({'upscaler': 'fsr3', 'show_fps': '1'})

        lines = self.path.read_text(encoding='utf-8').splitlines()
        self.assertEqual(lines, ['# keep this', 'upscaler=fsr3', 'effect_dof=0',
                                 'upscaler=fsr3', 'show_fps=1'])


if __name__ == '__main__':
    unittest.main()
