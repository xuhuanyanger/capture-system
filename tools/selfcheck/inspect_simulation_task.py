#!/usr/bin/env python3
"""Read-only verification of simulation tasks, including interrupted task detection."""
import argparse
import hashlib
import json
import logging
import os
from pathlib import Path
import stat

PROTOCOL_PATH = Path(__file__).resolve().parents[2] / 'config/protocol/simulation.json'
READ_CHUNK_BYTES = 64 * 1024
MAX_MANIFEST_BYTES = 1024 * 1024
MAX_MARKER_BYTES = 128


def read_regular_file(directory_descriptor, name, maximum_bytes):
    """Reject symlinks and nonregular files before consuming bounded metadata."""
    descriptor = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK,
                         dir_fd=directory_descriptor)
    with os.fdopen(descriptor, 'rb') as source:
        metadata = os.fstat(source.fileno())
        if not stat.S_ISREG(metadata.st_mode) or metadata.st_size > maximum_bytes:
            raise ValueError(f'{name}: invalid file type or metadata too large')
        result = source.read(maximum_bytes + 1)
        if len(result) > maximum_bytes:
            raise ValueError(f'{name}: metadata grew beyond size limit')
        return result


def digest_frame_file(directory_descriptor, frame_file):
    descriptor = os.open(frame_file, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK,
                         dir_fd=directory_descriptor)
    digest = hashlib.sha256()
    size_bytes = 0
    with os.fdopen(descriptor, 'rb') as source:
        if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
            raise ValueError('frame records must be a regular file')
        for chunk in iter(lambda: source.read(READ_CHUNK_BYTES), b''):
            size_bytes += len(chunk)
            digest.update(chunk)
    return size_bytes, digest.hexdigest()


def inspect_task(task_path):
    """Report integrity only; never repair, resume or promote an interrupted task."""
    protocol = json.loads(PROTOCOL_PATH.read_text())
    directory_descriptor = os.open(task_path, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        manifest_bytes = read_regular_file(directory_descriptor, protocol['manifest_file'], MAX_MANIFEST_BYTES)
        manifest = json.loads(manifest_bytes)
        if not isinstance(manifest, dict) or manifest.get('format') != protocol['format']:
            raise ValueError('unsupported simulation format')
        if manifest.get('task_id') != task_path.name or manifest.get('is_simulated') is not True:
            raise ValueError('task identity or simulation flag mismatch')
        entries = manifest.get('files')
        if not isinstance(entries, list) or len(entries) != 1 or not isinstance(entries[0], dict):
            raise ValueError('simulation manifest must contain exactly one frame file')
        entry = entries[0]
        if entry.get('path') != protocol['frame_record_file']:
            raise ValueError('unsupported frame file path')
        size_bytes, digest = digest_frame_file(directory_descriptor, protocol['frame_record_file'])
        if size_bytes != entry.get('size_bytes') or digest != entry.get('sha256'):
            raise ValueError('frame file size or SHA-256 mismatch')
        marker = read_regular_file(directory_descriptor, protocol['simulation_complete_file'], MAX_MARKER_BYTES)
        if marker.decode('ascii').strip() != hashlib.sha256(manifest_bytes).hexdigest():
            raise ValueError('completion marker does not match manifest SHA-256')
        if manifest.get('outcome') != 'completed':
            raise ValueError('failed task must not have a completion marker')
        return {'task_id': task_path.name, 'status': 'verified_simulation', 'size_bytes': size_bytes}
    finally:
        os.close(directory_descriptor)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('task', type=Path)
    arguments = parser.parse_args()
    logging.basicConfig(format='%(levelname)s %(message)s')
    try:
        print(json.dumps(inspect_task(arguments.task)))
    except (OSError, ValueError, UnicodeError) as error:
        logging.error('device_id=host-simulator task_id=%s inspection_failed=%s',
                      arguments.task.name, error)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
