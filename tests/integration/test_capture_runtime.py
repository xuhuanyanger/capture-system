"""Exercise the native CLI as an external process, including failure boundaries."""
import hashlib
import json
from pathlib import Path
import resource
import signal
import subprocess
import sys
import tempfile
import time
import unittest

INSPECTOR = Path(__file__).resolve().parents[2] / 'tools/selfcheck/inspect_simulation_task.py'
SERVICE_BINARY = str(Path(sys.argv.pop(1)).resolve())
PROCESS_TIMEOUT_SECONDS = 8
STARTUP_TIMEOUT_SECONDS = 3
STARTUP_POLL_SECONDS = 0.01
FRAME_COUNT = 3
STREAM_COUNT = 5
TEST_FRAME_RATE = 240
SOURCE_FAILURE_AFTER = 7


class CaptureRuntimeIntegration(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='capture-runtime-test-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def command(self, task_id='session', options=()):
        return [SERVICE_BINARY, '--simulate', '--output', str(self.root), '--task-id', task_id,
                '--frames', str(FRAME_COUNT), '--fps', str(TEST_FRAME_RATE), *options]

    def run_service(self, task_id='session', options=()):
        return subprocess.run(self.command(task_id, options), capture_output=True, text=True,
                              timeout=PROCESS_TIMEOUT_SECONDS, check=False)

    def load_manifest(self, task_id='session'):
        return json.loads((self.root / task_id / 'manifest.json').read_text())

    def test_complete_task_digests_and_frame_identity(self):
        result = self.run_service()
        self.assertEqual(0, result.returncode, result.stderr)
        task = self.root / 'session'
        manifest = self.load_manifest()
        self.assertEqual([FRAME_COUNT] * STREAM_COUNT, manifest['stream_counts'])
        self.assertTrue(manifest['is_simulated'])
        manifest_bytes = (task / 'manifest.json').read_bytes()
        self.assertEqual(hashlib.sha256(manifest_bytes).hexdigest(),
                         (task / '.simulation-complete').read_text().strip())
        self.assertFalse((task / '.complete').exists())
        frames = (task / 'frames.jsonl').read_bytes()
        self.assertEqual(hashlib.sha256(frames).hexdigest(), manifest['files'][0]['sha256'])
        self.assertEqual(len(frames), manifest['files'][0]['size_bytes'])
        records = [json.loads(line) for line in frames.splitlines()]
        self.assertEqual(FRAME_COUNT * STREAM_COUNT, len(records))
        for stream_id in range(STREAM_COUNT):
            selected = [record for record in records if record['stream_id'] == stream_id]
            self.assertEqual(list(range(FRAME_COUNT)), [record['sequence'] for record in selected])
            self.assertTrue(all(record['clock_domain'] == 'host_monotonic' for record in selected))
        events = [json.loads(line) for line in result.stderr.splitlines()]
        self.assertEqual(['PREPARING', 'READY', 'RECORDING', 'STOPPING', 'COMPLETED'],
                         [event['detail'] for event in events if event['event'] == 'state_changed'])

    def inspect_task(self):
        return subprocess.run([sys.executable, str(INSPECTOR), str(self.root / 'session')],
                              capture_output=True, text=True, timeout=PROCESS_TIMEOUT_SECONDS,
                              check=False)

    def test_inspector_rejects_corruption_and_missing_marker(self):
        self.assertEqual(0, self.run_service().returncode)
        self.assertEqual(0, self.inspect_task().returncode)
        records = self.root / 'session' / 'frames.jsonl'
        original = records.read_bytes()
        records.write_bytes(original + b'corrupted')
        self.assertEqual(1, self.inspect_task().returncode)
        records.write_bytes(original)
        self.root.joinpath('session', '.simulation-complete').unlink()
        self.assertEqual(1, self.inspect_task().returncode)

    def test_inspector_rejects_symlink(self):
        self.assertEqual(0, self.run_service().returncode)
        records = self.root / 'session' / 'frames.jsonl'
        external = self.root / 'external.jsonl'
        records.rename(external)
        records.symlink_to(external)
        self.assertEqual(1, self.inspect_task().returncode)

    def test_existing_task_is_not_overwritten(self):
        self.assertEqual(0, self.run_service().returncode)
        original = (self.root / 'session' / 'manifest.json').read_bytes()
        result = self.run_service()
        self.assertEqual(1, result.returncode)
        self.assertEqual(original, (self.root / 'session' / 'manifest.json').read_bytes())

    def test_source_failure_preserves_partial_task_without_marker(self):
        result = self.run_service(options=['--fail-after', str(SOURCE_FAILURE_AFTER)])
        self.assertEqual(1, result.returncode)
        manifest = self.load_manifest()
        self.assertEqual('failed', manifest['outcome'])
        self.assertEqual(SOURCE_FAILURE_AFTER, sum(manifest['stream_counts']))
        self.assertIn('source failure', manifest['reason'])
        self.assertFalse((self.root / 'session' / '.simulation-complete').exists())

    def test_backpressure_timeout_is_reported(self):
        result = self.run_service(options=['--queue-capacity', '1', '--queue-timeout-ms', '1',
                                          '--write-delay-ms', '50'])
        self.assertEqual(1, result.returncode)
        manifest = self.load_manifest()
        self.assertEqual('failed', manifest['outcome'])
        self.assertGreater(manifest['queue_timeouts'], 0)
        self.assertLessEqual(manifest['queue_peak'], 1)
        self.assertFalse((self.root / 'session' / '.simulation-complete').exists())

    def test_invalid_config_does_not_create_task(self):
        invalid_options = [('--streams', '0'), ('--workers', '0'), ('--frames', '-1'),
                           ('--fps', '241'), ('--queue-capacity', '0'), ('--frames', '1e3')]
        for option, value in invalid_options:
            with self.subTest(option=option, value=value):
                result = subprocess.run([SERVICE_BINARY, '--simulate', '--output', str(self.root),
                                         '--task-id', 'invalid', option, value], capture_output=True,
                                        text=True, timeout=PROCESS_TIMEOUT_SECONDS, check=False)
                self.assertEqual(2, result.returncode, result.stderr)
                self.assertFalse((self.root / 'invalid').exists())

    def test_path_traversal_and_duplicate_options_rejected(self):
        self.assertEqual(2, self.run_service(task_id='../escaped').returncode)
        self.assertEqual(2, self.run_service(options=['--streams', '1', '--streams', '2']).returncode)
        self.assertEqual([], list(self.root.iterdir()))

    def test_unwritable_root_returns_failed(self):
        self.root.joinpath('not-a-directory').write_text('occupied')
        command = [SERVICE_BINARY, '--simulate', '--output', str(self.root / 'not-a-directory'),
                   '--task-id', 'session']
        result = subprocess.run(command, capture_output=True, text=True,
                                timeout=PROCESS_TIMEOUT_SECONDS, check=False)
        self.assertEqual(1, result.returncode)
        self.assertEqual('FAILED', json.loads(result.stdout)['state'])

    def test_storage_write_failure_does_not_commit(self):
        def restrict_file_size():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            maximum_file_bytes = 1024
            resource.setrlimit(resource.RLIMIT_FSIZE, (maximum_file_bytes, maximum_file_bytes))

        result = subprocess.run(self.command(), capture_output=True, text=True,
                                preexec_fn=restrict_file_size, timeout=PROCESS_TIMEOUT_SECONDS,
                                check=False)
        self.assertEqual(1, result.returncode, result.stderr)
        self.assertEqual('failed', self.load_manifest()['outcome'])
        self.assertFalse((self.root / 'session' / '.simulation-complete').exists())

    def test_manifest_write_failure_replaces_success_reason(self):
        def restrict_file_size():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            maximum_file_bytes = 384
            resource.setrlimit(resource.RLIMIT_FSIZE, (maximum_file_bytes, maximum_file_bytes))

        command = [SERVICE_BINARY, '--simulate', '--output', str(self.root), '--task-id', 'session',
                   '--streams', '1', '--frames', '1']
        result = subprocess.run(command, capture_output=True, text=True,
                                preexec_fn=restrict_file_size, timeout=PROCESS_TIMEOUT_SECONDS,
                                check=False)
        self.assertEqual(1, result.returncode, result.stderr)
        summary = json.loads(result.stdout)
        self.assertEqual('FAILED', summary['state'])
        self.assertNotEqual('source_exhausted', summary['reason'])
        self.assertFalse((self.root / 'session' / '.simulation-complete').exists())

    def test_sigterm_stops_waiting_source_and_preserves_partial_data(self):
        command = [SERVICE_BINARY, '--simulate', '--output', str(self.root), '--task-id', 'signal',
                   '--frames', '1000', '--fps', '1']
        with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as process:
            try:
                deadline = time.monotonic() + STARTUP_TIMEOUT_SECONDS
                records = self.root / 'signal' / 'frames.jsonl'
                while not records.exists() or records.stat().st_size == 0:
                    if time.monotonic() > deadline or process.poll() is not None:
                        self.fail('service did not begin recording')
                    time.sleep(STARTUP_POLL_SECONDS)
                process.send_signal(signal.SIGTERM)
                output, errors = process.communicate(timeout=PROCESS_TIMEOUT_SECONDS)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.communicate()
        self.assertEqual(1, process.returncode, errors)
        self.assertEqual('stop_requested', json.loads(output)['reason'])
        self.assertFalse((self.root / 'signal' / '.simulation-complete').exists())
        self.assertEqual('failed', self.load_manifest('signal')['outcome'])


if __name__ == '__main__':
    unittest.main()
