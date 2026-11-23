#!/usr/bin/env python3
"""Collect read-only board and media topology evidence without starting a stream."""
import argparse
import json
import logging
from pathlib import Path
import platform
import shutil
import subprocess

COMMAND_TIMEOUT_SECONDS = 10
PROBE_COMMANDS = {
    'media_topology': ['media-ctl', '--print-topology'],
    'video_devices': ['v4l2-ctl', '--list-devices'],
    'audio_devices': ['arecord', '--list-devices'],
}


def run_probe(name, command):
    if shutil.which(command[0]) is None:
        return {'status': 'tool_missing', 'tool': command[0]}
    try:
        result = subprocess.run(command, capture_output=True, text=True, check=False,
                                timeout=COMMAND_TIMEOUT_SECONDS)
    except (OSError, subprocess.TimeoutExpired) as error:
        logging.error('device_id=local-board task_id=probe probe=%s error=%s', name, error)
        return {'status': 'failed', 'error': str(error)}
    return {'status': 'ok' if result.returncode == 0 else 'failed',
            'exit_code': result.returncode, 'output': result.stdout, 'error': result.stderr}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--device', type=Path, help='explicit V4L2 node for format inspection')
    arguments = parser.parse_args()
    logging.basicConfig(format='%(levelname)s %(message)s')
    report = {'architecture': platform.machine(), 'kernel': platform.release(), 'probes': {}}
    commands = dict(PROBE_COMMANDS)
    if arguments.device is not None:
        if not str(arguments.device).startswith('/dev/video') or not arguments.device.is_absolute():
            parser.error('--device must be an absolute /dev/video node')
        commands['video_formats'] = ['v4l2-ctl', '--device', str(arguments.device), '--list-formats-ext']
    for name, command in commands.items():
        report['probes'][name] = run_probe(name, command)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if all(probe['status'] == 'ok' for probe in report['probes'].values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
