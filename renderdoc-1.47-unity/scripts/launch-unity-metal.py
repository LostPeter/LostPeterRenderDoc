#!/usr/bin/env python3
"""Launch an arm64 Unity Editor with this environment's native Metal capture layer."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time
from workspace import ROOT, build_directory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project', type=Path, required=True)
    parser.add_argument('--editor', type=Path)
    parser.add_argument('--wait-pid', type=int)
    parser.add_argument('--batch-probe', action='store_true')
    parser.add_argument('--wait', action='store_true', help='Wait for the launched Editor to exit')
    parser.add_argument('--execute-method')
    parser.add_argument('--capture-on-start', action='store_true')
    parser.add_argument('--log-file', type=Path)
    parser.add_argument('--native-log', type=Path, help='Preserve this Editor native capture log while waiting')
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    if args.native_log and not (args.batch_probe or args.wait):
        parser.error('--native-log requires --wait or --batch-probe')
    project = args.project.resolve()
    if args.capture_on_start and args.execute_method:
        parser.error('--capture-on-start and --execute-method are mutually exclusive')
    version_file = project / 'ProjectSettings/ProjectVersion.txt'
    if not version_file.is_file():
        parser.error('Not a Unity project: ' + str(project))
    version = next(line.split(':', 1)[1].strip() for line in version_file.read_text().splitlines()
                   if line.startswith('m_EditorVersion:'))
    editor = args.editor
    if not editor:
        candidates = [Path.home() / 'UnityEngine' / ('Unity' + version) / 'Unity.app',
                      Path('/Applications/Unity/Hub/Editor') / version / 'Unity.app']
        editor = next((p for p in candidates if p.exists()), None)
    if not editor:
        parser.error('Editor not found; specify --editor /path/to/Unity.app')
    editor = editor.resolve()
    executable = editor / 'Contents/MacOS/Unity' if editor.suffix == '.app' else editor
    build = build_directory()
    library = build / 'lib/librenderdoc.dylib'
    if not executable.is_file() or not library.is_file():
        parser.error('Missing Unity executable or local RenderDoc Release library')
    key = hashlib.sha256(str(project).encode()).hexdigest()[:12]
    profile = ROOT / 'runtime/unity-editor' / key
    session = time.strftime('%Y%m%d-%H%M%S') + '-' + str(time.time_ns() % 1000000000).zfill(9)
    captures = ROOT / 'runtime/captures/unity' / key / session
    capture_report = profile / 'logs' / ('capture-' + session + '.json')
    env = os.environ.copy()
    # ResetHookingEnvVars restores even an empty original preload before Unity starts helpers.
    env['RENDERDOC_ORIGPRELOAD'] = env.get('DYLD_INSERT_LIBRARIES', '')
    env['RENDERDOC_ORIGLIBPATH'] = env.get('DYLD_LIBRARY_PATH', '')
    env['DYLD_INSERT_LIBRARIES'] = str(library)
    variables = {
        'RENDERDOC_UNITY_ROOT': str(ROOT),
        'RENDERDOC_UNITY_LIBRARY': str(library),
        'RENDERDOC_CONFIG_DIR': str(profile / 'config'),
        'RENDERDOC_TEMP': str(profile / 'tmp'),
        'RENDERDOC_WORKSPACE_NAME': 'RenderDoc Unity Editor',
        'RENDERDOC_CAPFILE': str(captures / 'capture'),
        'RENDERDOC_UNITY_CAPTURE_REPORT': str(capture_report),
        'XDG_DATA_HOME': str(profile / 'share'),
        'VK_IMPLICIT_LAYER_PATH': str(profile / 'share/vulkan/implicit_layer.d'),
    }
    env.update(variables)
    log = (args.log_file or profile / 'logs/Editor.log').resolve()
    command = [str(executable), '-projectPath', str(project), '-force-metal', '-logFile', str(log)]
    if args.batch_probe:
        command += ['-batchmode']
        if not args.execute_method:
            command += ['-quit']
    if args.capture_on_start:
        args.execute_method = 'RenderDocUnity.MetalCapture.CaptureOnceFromCommandLine'
    if args.execute_method:
        command += ['-executeMethod', args.execute_method]
    report = {'project': str(project), 'unity_version': version, 'editor': str(executable),
              'library': str(library), 'profile': str(profile), 'captures': str(captures),
              'command': command, 'environment': variables}
    if args.dry_run:
        print(json.dumps(report, indent=2))
        return 0
    if args.wait_pid:
        deadline = time.monotonic() + 120
        while time.monotonic() < deadline:
            try:
                os.kill(args.wait_pid, 0)
            except ProcessLookupError:
                break
            time.sleep(0.25)
        else:
            raise RuntimeError('Previous Editor did not exit; no second Editor was launched')
    lock = project / 'Temp/UnityLockfile'
    if lock.exists():
        # A crashed Editor can leave an empty lock file behind. Do not delete it or mistake it
        # for a running Editor; check whether a process actually has the file open.
        opened = subprocess.run(['/usr/sbin/lsof', '-t', str(lock)], capture_output=True, text=True)
        if opened.stdout.strip():
            raise RuntimeError('Project is already open. Use the integration restart menu or close its Editor first.')
    for path in [profile / 'config', profile / 'tmp', profile / 'logs', log.parent, captures,
                 profile / 'share/vulkan/implicit_layer.d']:
        path.mkdir(parents=True, exist_ok=True)
    manifest = json.loads((ROOT / 'runtime/share/vulkan/implicit_layer.d/renderdoc_capture.json').read_text())
    manifest['layer']['library_path'] = str(library)
    (profile / 'share/vulkan/implicit_layer.d/renderdoc_capture.json').write_text(
        json.dumps(manifest, indent=2) + '\n')
    native_folder = profile / 'tmp/RenderDoc'
    previous_logs = set(native_folder.glob('*.log'))
    with (profile / 'logs/Editor.console.log').open('w') as output:
        process = subprocess.Popen(command, env=env, stdout=output, stderr=subprocess.STDOUT, start_new_session=True)
    report['pid'] = process.pid
    (profile / 'launch.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2), flush=True)
    if args.native_log:
        args.native_log.parent.mkdir(parents=True, exist_ok=True)
        previous_stat = None
        while process.poll() is None:
            candidates = [p for p in native_folder.glob('*.log') if p not in previous_logs]
            if candidates:
                try:
                    current = max(candidates, key=lambda p: p.stat().st_mtime_ns)
                    info = current.stat()
                    stamp = (str(current), info.st_size, info.st_mtime_ns)
                    if stamp != previous_stat:
                        args.native_log.write_bytes(current.read_bytes())
                        previous_stat = stamp
                except FileNotFoundError:
                    pass # normal RenderDoc shutdown removes its native log
            time.sleep(0.1)
        return process.returncode
    return process.wait() if args.batch_probe or args.wait else 0


if __name__ == '__main__':
    sys.exit(main())
