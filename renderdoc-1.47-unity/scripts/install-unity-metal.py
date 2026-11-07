#!/usr/bin/env python3
"""Install the reviewed Editor package, backing up exactly the files being replaced."""
import argparse
import hashlib
import json
import shutil
import time
from pathlib import Path
from workspace import ROOT

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--project', type=Path, required=True)
parser.add_argument('--dry-run', action='store_true')
args = parser.parse_args()
project = args.project.resolve()
if not (project / 'ProjectSettings/ProjectVersion.txt').is_file():
    parser.error('Not a Unity project')
package = ROOT / 'unity-integration/com.renderdoc.metal'
files = {Path('Packages/com.renderdoc.metal') / p.relative_to(package): p.read_bytes()
         for p in sorted(package.rglob('*')) if p.is_file() and not any(part.startswith('.') for part in p.relative_to(package).parts)}
settings = Path('ProjectSettings/RenderDocUnity.json')
previous = json.loads((project / settings).read_text()) if (project / settings).exists() else {}
previous['environmentRoot'] = str(ROOT)
files[settings] = (json.dumps(previous, ensure_ascii=False, indent=2) + '\n').encode()
for relative in files:
    destination = project / relative
    if destination.is_symlink() or not destination.resolve().is_relative_to(project):
        parser.error('Installation target must stay within the selected project: ' + str(destination))
report = {'project': str(project), 'environment': str(ROOT), 'files': [str(project / p) for p in files],
          'render_settings_changed': False}
if not args.dry_run:
    key = hashlib.sha256(str(project).encode()).hexdigest()[:12]
    backup = ROOT / 'build/unity-integration-backups' / (key + '-' + time.strftime('%Y%m%d-%H%M%S'))
    backup.mkdir(parents=True, exist_ok=False)
    records = []
    for relative, content in files.items():
        destination = project / relative
        exists = destination.exists()
        if exists:
            saved = backup / 'files' / relative
            saved.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(destination, saved)
        records.append({'path': str(relative), 'existed': exists, 'installed_sha256': hashlib.sha256(content).hexdigest()})
    (backup / 'manifest.json').write_text(json.dumps({'project': str(project), 'files': records}, indent=2) + '\n')
    for relative, content in files.items():
        destination = project / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        temporary = destination.with_name(destination.name + '.renderdoc-tmp')
        temporary.write_bytes(content)
        temporary.replace(destination)
    report['backup'] = str(backup)
print(json.dumps(report, ensure_ascii=False, indent=2))
