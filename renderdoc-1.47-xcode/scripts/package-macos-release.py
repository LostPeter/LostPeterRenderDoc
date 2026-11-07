#!/usr/bin/env python3
"""Package this environment's arm64 Release with relocatable Qt/Python dependencies."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import zipfile
from datetime import datetime

ROOT = Path(__file__).resolve().parents[1]


def run(*args):
    print('+', ' '.join(map(str, args)), flush=True)
    try:
        return subprocess.check_output(list(map(str, args)), text=True, stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as error:
        print(error.output, flush=True)
        raise


def macho(path):
    with path.open('rb') as stream:
        return stream.read(4) in (b'\xcf\xfa\xed\xfe', b'\xfe\xed\xfa\xcf',
                                  b'\xca\xfe\xba\xbe', b'\xbe\xba\xfe\xca')


def dependencies(path):
    deps = [line.strip().split(' (compatibility')[0]
            for line in run('otool', '-L', path).splitlines()[1:]]
    own_id = run('otool', '-D', path).splitlines()[1:]
    return [dep for dep in deps if dep not in own_id]


def create_image(stage, install, stem, name, tag, report):
    dmg = install / (stem + '-macOS-arm64-' + tag + '.dmg')
    assert not dmg.exists(), 'Refusing to overwrite existing DMG'
    print(run('hdiutil', 'create', '-volname', name, '-srcfolder', stage,
              '-format', 'UDZO', '-fs', 'HFS+', dmg))
    print(run('hdiutil', 'verify', dmg))
    digest = hashlib.sha256(dmg.read_bytes()).hexdigest()
    dmg.with_suffix('.dmg.sha256').write_text(digest + '  ' + dmg.name + '\n')
    report.update(dmg=str(dmg), bytes=dmg.stat().st_size, sha256=digest)
    (install / ('package-' + tag + '.json')).write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage-only', action='store_true')
    parser.add_argument('--image-from-stage', action='store_true')
    parser.add_argument('--tag', default=datetime.now().strftime('%Y%m%d-%H%M%S'))
    args = parser.parse_args()
    identity = json.loads((ROOT / 'environment.json').read_text())
    trace = identity['metal_native_capture']
    name = 'RenderDoc Metal GPU Trace' if trace else 'RenderDoc GL-Vulkan-Metal'
    stem = 'RenderDoc-1.47-Metal-GPU-Trace' if trace else 'RenderDoc-1.47-GL-Vulkan-Metal'
    bundle_id = identity['bundle_id'] + '.release'
    build = ROOT / 'build/macos-arm64-make-release'
    cache = (build / 'CMakeCache.txt').read_text()
    assert 'CMAKE_BUILD_TYPE:STRING=Release' in cache
    assert 'CMAKE_OSX_ARCHITECTURES:STRING=arm64' in cache
    stage = ROOT / 'build/packages' / args.tag
    if args.image_from_stage:
        install = ROOT / 'install'
        report = json.loads((install / ('package-' + args.tag + '.json')).read_text())
        run('codesign', '--verify', '--deep', '--strict', report['app'])
        create_image(stage, install, stem, name, args.tag, report)
        return
    stage.mkdir(parents=True, exist_ok=False)
    app = stage / (name + '.app')
    shutil.copytree(build / 'bin/qrenderdoc.app', app, symlinks=True)
    contents = app / 'Contents'
    # The development bundle contains a Homebrew plugin symlink. Deploy only required plugins.
    plugins = contents / 'qtplugins'
    if plugins.is_symlink():
        plugins.unlink()
    cli = contents / 'MacOS/renderdoccmd'
    shutil.copy2(build / 'bin/renderdoccmd', cli)
    frameworks = contents / 'Frameworks'
    frameworks.mkdir(exist_ok=True)
    qt = Path(run('brew', '--prefix', 'qt@5').strip())
    python = Path(run('brew', '--prefix', 'python@3.11').strip())
    brew = Path(run('brew', '--prefix').strip())
    py_source = python / 'Frameworks/Python.framework/Versions/3.11'
    # Homebrew's bin/python3.11 is a launcher that spawns Python.app. Bundle the interpreter.
    shutil.copy2(py_source / 'Resources/Python.app/Contents/MacOS/Python',
                 contents / 'MacOS/python3.11')
    py_version = frameworks / 'Python.framework/Versions/3.11'
    py_version.mkdir(parents=True)
    shutil.copy2(py_source / 'Python', py_version / 'Python')
    shutil.copytree(py_source / 'Resources', py_version / 'Resources', symlinks=True,
                    ignore=shutil.ignore_patterns('Python.app'))
    py_lib = py_version / 'lib/python3.11'
    py_lib.mkdir(parents=True)
    shutil.copytree(py_source / 'lib/python3.11/lib-dynload', py_lib / 'lib-dynload')
    # Python ignores PYTHONDONTWRITEBYTECODE in this embedded application. Zip imports avoid
    # adding __pycache__ resources to a signed app after the user first launches it.
    shutil.copy2(py_source / 'lib/python3.11/os.py', py_lib / 'os.py')
    with zipfile.ZipFile(py_version / 'lib/python311.zip', 'w', zipfile.ZIP_STORED) as archive:
        for source in (py_source / 'lib/python3.11').rglob('*'):
            relative = source.relative_to(py_source / 'lib/python3.11')
            if any(part in ['__pycache__', 'test', 'tests', 'site-packages', 'lib-dynload']
                   or part.startswith('config-') for part in relative.parts):
                continue
            if source.is_file() and source.suffix != '.pyc':
                archive.write(source, relative)
    (frameworks / 'Python.framework/Versions/Current').symlink_to('3.11')
    for item in ['Python', 'Resources']:
        (frameworks / 'Python.framework' / item).symlink_to('Versions/Current/' + item)
    print(run(qt / 'bin/macdeployqt', app, '-no-strip', '-verbose=1', '-executable=' + str(cli)))
    # qrenderdoc explicitly adds Contents/qtplugins; point it at the deployed plugin directory.
    deployed = contents / 'plugins'
    plugins.symlink_to(os.path.relpath(deployed, contents))

    # Recursively relocate Python extension dependencies and remaining Homebrew dylibs.
    # Absolute dependencies under Apple system directories are intentionally retained.
    queue = [p for p in app.rglob('*') if p.is_file() and not p.is_symlink() and macho(p)]
    copied = {}
    for binary in queue:
        binary.chmod(binary.stat().st_mode | 0o200)
        for dep in dependencies(binary):
            if dep.startswith('@rpath/'):
                relative = dep.removeprefix('@rpath/')
                existing = next((p for p in [frameworks / relative, contents / 'lib' / relative]
                                 if p.exists()), None)
                if existing:
                    run('install_name_tool', '-change', dep,
                        '@loader_path/' + os.path.relpath(existing, binary.parent), binary)
                    continue
                # macdeployqt can miss transitive @rpath libraries (e.g. Brotli/SharpYUV).
                # Resolve them from Homebrew at packaging time, never at application runtime.
                source = brew / 'lib' / relative
                assert source.exists(), ('Unresolved rpath dependency', binary, dep)
            elif not dep.startswith('/') or dep.startswith(('/System/', '/usr/lib/')):
                continue
            else:
                source = Path(dep)
            assert source.exists(), (binary, dep)
            if '.framework/' in dep:
                match = re.search(r'([^/]+\.framework)/(.*)', dep)
                relative = match.group(1) + '/' + match.group(2)
                destination = frameworks / relative
                assert destination.exists(), ('Framework was not deployed', dep)
            else:
                relative = source.name
                destination = frameworks / relative
                if not destination.exists():
                    shutil.copy2(source.resolve(), destination)
                    queue.append(destination)
                if relative in copied:
                    assert copied[relative] == source.resolve(), ('Conflicting dylibs', dep)
                copied[relative] = source.resolve()
            new_dep = '@loader_path/' + os.path.relpath(destination, binary.parent)
            run('install_name_tool', '-change', dep, new_dep, binary)

    # Make @rpath core and framework lookups independent of the working directory.
    for binary in queue:
        load_commands = run('otool', '-l', binary)
        if 'cmd LC_ID_DYLIB' in load_commands:
            relative = str(binary.relative_to(frameworks)) if frameworks in binary.parents else binary.name
            run('install_name_tool', '-id', '@rpath/' + relative, binary)
        for old in re.findall(r'cmd LC_RPATH\n.*?path (.*?) \(offset', load_commands, re.S):
            if old.startswith(('/opt/', '/Users/', '$ORIGIN')):
                run('install_name_tool', '-delete_rpath', old, binary)
        if binary == contents / 'MacOS/qrenderdoc' or binary == cli:
            for rpath in ['@executable_path/../lib', '@executable_path/../Frameworks']:
                if 'path ' + rpath + ' (offset' not in load_commands:
                    run('install_name_tool', '-add_rpath', rpath, binary)

    info_path = contents / 'Info.plist'
    info = plistlib.loads(info_path.read_bytes())
    info.pop('LSEnvironment', None)
    info.update(CFBundleName=name, CFBundleDisplayName=name, CFBundleIdentifier=bundle_id,
                CFBundleVersion='1.47.0', CFBundleSupportedPlatforms=['MacOSX'])
    info_path.write_bytes(plistlib.dumps(info))
    resources = contents / 'Resources'
    (resources / 'qt.conf').write_text('[Paths]\nPlugins = plugins\n')
    layer_dir = resources / 'vulkan/implicit_layer.d'
    layer_dir.mkdir(parents=True)
    layer = json.loads((ROOT / 'runtime/share/vulkan/implicit_layer.d/renderdoc_capture.json').read_text())
    layer['layer']['library_path'] = '../../../lib/librenderdoc.dylib'
    (layer_dir / 'renderdoc_capture.json').write_text(json.dumps(layer, indent=2) + '\n')
    executable = contents / 'MacOS/qrenderdoc'
    executable.rename(executable.with_name('qrenderdoc-bin'))
    executable.write_text('''#!/bin/bash
set -euo pipefail
CONTENTS="$(cd "$(dirname "$0")/.." && pwd)"
PROFILE="$HOME/Library/Application Support/''' + bundle_id + '''"
export RENDERDOC_CONFIG_DIR="$PROFILE/config"
export RENDERDOC_TEMP="$HOME/Library/Caches/''' + bundle_id + '''/tmp"
export RENDERDOC_WORKSPACE_NAME="''' + name + '''"
export XDG_DATA_HOME="$PROFILE/share"
export VK_IMPLICIT_LAYER_PATH="$XDG_DATA_HOME/vulkan/implicit_layer.d"
export VK_DRIVER_FILES="$CONTENTS/plugins/MoltenVK/MoltenVK_icd.json"
export VK_ICD_FILENAMES="$VK_DRIVER_FILES"
export QT_PLUGIN_PATH="$CONTENTS/qtplugins"
export PATH="$CONTENTS/MacOS:$PATH"
mkdir -p "$RENDERDOC_CONFIG_DIR" "$RENDERDOC_TEMP" "$VK_IMPLICIT_LAYER_PATH"
"$CONTENTS/MacOS/python3.11" -I -S -c 'import json,sys; p=json.load(open(sys.argv[1])); p["layer"]["library_path"]=sys.argv[3]; open(sys.argv[2],"w").write(json.dumps(p,indent=2)+"\\n")' \\
  "$CONTENTS/Resources/vulkan/implicit_layer.d/renderdoc_capture.json" \\
  "$VK_IMPLICIT_LAYER_PATH/renderdoc_capture.json" "$CONTENTS/lib/librenderdoc.dylib"
exec "$CONTENTS/MacOS/qrenderdoc-bin" "$@"
''')
    executable.chmod(0o755)
    licenses = resources / 'licenses'
    licenses.mkdir(exist_ok=True)
    shutil.copy2(ROOT / 'renderdoc-1.47/LICENSE.md', licenses / 'RenderDoc-LICENSE.md')
    for license_file in qt.glob('LICENSE*'):
        if license_file.is_file():
            shutil.copy2(license_file, licenses / ('Qt-' + license_file.name))
    shutil.copy2(py_source / 'lib/python3.11/LICENSE.txt', licenses / 'Python-LICENSE.txt')
    readme = (f'{name} 1.47 — Mac Arm64 Release\n\n'
              f'要求 macOS {info["LSMinimumSystemVersion"]} 或以上，Apple Silicon。\n'
              f'将“{name}.app”拖到 Applications 后启动。两种版本可同时安装。\n'
              f'用户配置：~/Library/Application Support/{bundle_id}/\n'
              '已内置 Qt、Python 标准库、Vulkan loader 和 MoltenVK，无需 Homebrew。\n'
              '使用本地 ad-hoc 签名，未做 Developer ID 签名或 Apple 公证。\n'
              + ('Metal 使用 GPU trace / Xcode 外部回放；需另装 Xcode。Instruments 流程尚未验收。\n'
                 if trace else '包含 GL/Vulkan 及实验性内部原生 Metal 捕获、分析与回放。Metal shader 调试需 Apple Metal 编译器。\n'))
    (stage / '安装说明.txt').write_text(readme)
    (stage / 'Applications').symlink_to('/Applications')
    (contents / 'Resources/安装说明.txt').write_text(readme)

    # Sign individual Mach-O files first, then nested frameworks and the outer app.
    binaries = [p for p in app.rglob('*') if p.is_file() and not p.is_symlink() and macho(p)]
    for binary in binaries:
        run('codesign', '--force', '--sign', '-', binary)
    for framework in sorted(frameworks.glob('*.framework')):
        run('codesign', '--force', '--sign', '-', framework)
    run('codesign', '--force', '--sign', '-', app)
    run('codesign', '--verify', '--deep', '--strict', app)
    audit = []
    for binary in binaries:
        assert 'arm64' in run('lipo', '-archs', binary)
        for dep in dependencies(binary):
            assert not dep.startswith(('/opt/', '/Users/')), (binary, dep)
            if dep.startswith('@loader_path/'):
                resolved = binary.parent / dep.removeprefix('@loader_path/')
                assert resolved.exists() and app in resolved.resolve().parents, (binary, dep)
            if dep.startswith('@rpath/'):
                assert any((folder / dep.removeprefix('@rpath/')).exists()
                           for folder in [frameworks, contents / 'lib']), (binary, dep)
        audit.append(str(binary.relative_to(app)))
    for link in app.rglob('*'):
        if link.is_symlink():
            assert link.exists() and app in link.resolve().parents, ('External bundle link', link)
    install = ROOT / 'install'
    install.mkdir(exist_ok=True)
    report = {'app': str(app), 'bundle_id': bundle_id, 'minimum_macos': info['LSMinimumSystemVersion'],
              'build': str(build), 'macho_files_audited': len(audit), 'architecture': 'arm64',
              'signing': 'ad-hoc, not notarized', 'source_core_sha256': hashlib.sha256(
                  (build / 'lib/librenderdoc.dylib').read_bytes()).hexdigest()}
    if not args.stage_only:
        create_image(stage, install, stem, name, args.tag, report)
    (install / ('package-' + args.tag + '.json')).write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
