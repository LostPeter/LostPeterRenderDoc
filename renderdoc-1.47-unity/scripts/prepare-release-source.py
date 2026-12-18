#!/usr/bin/env python3
"""Stage v11 GUI/v9 native sources without publishing the unfinished v10 SDK."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'renderdoc-1.47'
PATCH = ROOT / 'scripts/unity-release-v9-native.patch'
BASELINE = json.loads((PATCH.with_suffix('.json')).read_text())
STAGE = ROOT / 'build/release-source-v11-v9'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    files = sorted(p for p in SOURCE.rglob('*') if p.is_file())
    fingerprint = hashlib.sha256(PATCH.read_bytes())
    for path in files:
        fingerprint.update(str(path.relative_to(SOURCE)).encode())
        fingerprint.update(bytes.fromhex(digest(path)))
    identity = fingerprint.hexdigest()
    manifest_path = STAGE.parent / 'release-source-v11-v9.json'
    if STAGE.exists():
        saved = json.loads(manifest_path.read_text())
        if saved['development_source_sha256'] != identity:
            raise RuntimeError('Release sources changed; archive the existing release source and build before reconfiguring')
        for row in saved['staged_files']:
            if digest(STAGE / row['path']) != row['sha256']:
                raise RuntimeError('Release source was modified: ' + row['path'])
        print(STAGE)
        return

    for row in BASELINE['files']:
        if digest(SOURCE / row['path']) != row['development_sha256']:
            raise RuntimeError('Review the v10 exclusion patch for changed source: ' + row['path'])
    shutil.copytree(SOURCE, STAGE, symlinks=False)
    subprocess.run(['patch', '--batch', '--fuzz=0', '-R', '-p1', '-i', str(PATCH)],
                   cwd=STAGE, stdout=sys.stderr, check=True)
    for row in BASELINE['files']:
        if digest(STAGE / row['path']) != row['v9_sha256']:
            raise RuntimeError('v9 native baseline mismatch: ' + row['path'])
    for name in ['metal_shader_symbols.h', 'metal_shader_symbols.cpp']:
        (STAGE / 'renderdoc/driver/metal' / name).unlink()
    staged = [{'path': str(p.relative_to(STAGE)), 'sha256': digest(p)}
              for p in sorted(STAGE.rglob('*')) if p.is_file()]
    manifest_path.write_text(json.dumps({
        'development_source': str(SOURCE), 'development_source_sha256': identity,
        'release_source': str(STAGE), 'gui': 'v11', 'native_sdk': 'v9',
        'excluded': 'unfinished v10 Metal shader debug symbols',
        'staged_files': staged,
    }, indent=2) + '\n')
    print(STAGE)


if __name__ == '__main__':
    main()
