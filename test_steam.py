import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import patch as game


class TestSteam(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.app = Path(temp.name).resolve() / 'Test.app'
        self.dll = self.app / game.DLL
        self.dll.parent.mkdir(parents=True)
        self.original = game.stock(game.APP)
        self.dll.write_bytes(self.original)
        for obj in (patch.object(game, 'APP', self.app), patch.object(game, 'closed'),
                    patch.object(game, 'compile_plugin',
                                 side_effect=lambda path: path.write_bytes(b'fake plugin'))):
            obj.start()
            self.addCleanup(obj.stop)

    def verify_installed(self):
        self.assertEqual(game.mode(self.app, self.dll.read_bytes()), 'native')
        self.assertTrue(self.dll.with_name(game.PLUGIN).is_file())
        self.assertEqual(self.dll.with_suffix('.dll.bak').read_bytes(), self.original)

    def test_persistent_until_manual_restore(self):
        with patch('subprocess.run') as run:
            game.launch(self.app)
            run.assert_called_once_with(['/usr/bin/open', 'steam://rungameid/728880'], check=True)
            self.verify_installed()
            game.launch(self.app)
            self.verify_installed()
        game.apply(self.app, True)
        self.assertEqual(self.dll.read_bytes(), self.original)
        self.assertFalse(self.dll.with_name(game.PLUGIN).exists())

    def test_upgrade_v1_then_manual_restore(self):
        library = self.dll.with_name(game.PLUGIN)
        self.dll.with_suffix('.dll.bak').write_bytes(self.original)
        self.dll.write_bytes(game.assembly.patch(self.original, library, refresh=False))
        self.assertEqual(game.mode(self.app, self.dll.read_bytes()), 'native-v1')
        game.apply(self.app, False)
        self.verify_installed()
        game.apply(self.app, True)
        self.assertEqual(self.dll.read_bytes(), self.original)

    def test_failed_launch_keeps_patch(self):
        with patch('subprocess.run', side_effect=OSError), self.assertRaises(OSError):
            game.launch(self.app)
        self.verify_installed()

    def test_direct_and_virtual_switch_and_restore(self):
        game.apply(self.app, False)
        self.verify_installed()
        with patch('subprocess.run') as run:
            game.launch(self.app, direct=True)
            run.assert_called_once_with(['/usr/bin/open', 'steam://rungameid/728880'], check=True)
        self.assertEqual(game.mode(self.app, self.dll.read_bytes()), 'direct')
        game.apply(self.app, False)
        self.verify_installed()
        game.apply(self.app, False, direct=True)
        game.apply(self.app, True)
        self.assertEqual(self.dll.read_bytes(), self.original)
        self.assertFalse(self.dll.with_name(game.PLUGIN).exists())

    def test_running_game_untouched(self):
        game.closed.side_effect = ValueError('running')
        with self.assertRaises(ValueError):
            game.launch(self.app)
        self.assertEqual(self.dll.read_bytes(), self.original)
