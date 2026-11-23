"""Check board-entry fail-fast behavior without requiring camera or codec hardware."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

VIDEO_BINARY = str(Path(sys.argv.pop(1)).resolve())
PROCESS_TIMEOUT_SECONDS = 5


class BoardVideoCommandLine(unittest.TestCase):
    def test_help(self):
        result = subprocess.run([VIDEO_BINARY, '--help'], capture_output=True, text=True,
                                timeout=PROCESS_TIMEOUT_SECONDS, check=False)
        self.assertEqual(0, result.returncode)
        self.assertIn('V4L2', result.stdout)

    def test_missing_camera_does_not_start_or_create_task(self):
        with tempfile.TemporaryDirectory(prefix='board-video-cli-') as root:
            missing = str(Path(root) / 'missing-camera')
            command = [VIDEO_BINARY, '--camera', missing, '--output', root, '--task-id', 'test',
                       '--width', '1920', '--height', '1200', '--fps', '30', '--bitrate', '8000000',
                       '--frames', '3', '--timeout-ms', '1000']
            result = subprocess.run(command, capture_output=True, text=True,
                                    timeout=PROCESS_TIMEOUT_SECONDS, check=False)
            self.assertEqual(1, result.returncode)
            self.assertFalse(Path(root, 'test').exists())

    def test_unknown_option_rejected(self):
        result = subprocess.run([VIDEO_BINARY, '--unknown', 'value'], capture_output=True,
                                text=True, timeout=PROCESS_TIMEOUT_SECONDS, check=False)
        self.assertEqual(1, result.returncode)
        self.assertIn('unknown video option', result.stderr)


if __name__ == '__main__':
    unittest.main()
