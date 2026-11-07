#!/usr/bin/env python3
"""Check a Unity Metal capture, scene draw state, repeatability, and RDC save/reload."""
import argparse
import hashlib
import json
import sys
from pathlib import Path
from workspace import configure_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture', type=Path)
parser.add_argument('--report', type=Path, required=True)
parser.add_argument('--save-as', type=Path)
parser.add_argument('--size', type=int, nargs=2, default=[1080, 1920])
parser.add_argument('--require-game-view-output', action='store_true')
args = parser.parse_args()
build, _, _ = configure_environment()
sys.path.insert(0, str(build / 'lib'))
import renderdoc as rd
rd.InitialiseReplay(rd.GlobalEnvironment(), [])
rd.SetDebugLogFile(str(args.report.resolve().with_suffix('.native.log.runtime')))
file = None
controller = None
report = {'capture': str(args.capture.resolve()), 'build': str(build), 'size': args.size}
failed = False

def walk(items):
    for item in items:
        yield item
        yield from walk(item.children)

def check(export=False):
    properties = controller.GetAPIProperties()
    assert properties.pipelineType == rd.GraphicsAPI.Metal
    assert properties.localRenderer == rd.GraphicsAPI.Metal
    structured = controller.GetStructuredFile()
    actions = list(walk(controller.GetRootActions()))
    draws = [a for a in actions if a.flags & rd.ActionFlags.Drawcall]
    assert draws, 'No draws in Unity frame'
    textures = {t.resourceId: t for t in controller.GetTextures()}
    scene_draws = [a for a in draws if any(r in textures and
                   [textures[r].width, textures[r].height] == args.size for r in a.outputs)]
    meshes = [a for a in scene_draws if a.numIndices > 6 or a.numInstances > 1]
    assert meshes, 'The capture contains no scene mesh draws at the Game View resolution'
    candidates = [t for t in textures.values() if [t.width, t.height] == args.size and t.msSamp == 1
                  and not t.format.Name().startswith('D') and 'S8' != t.format.Name()]
    assert candidates, 'No resolved Game View color texture'
    presents = [a for a in actions if a.flags & rd.ActionFlags.Present]
    assert presents, 'No present action'
    final = textures.get(presents[-1].copyDestination)
    if args.require_game_view_output:
        assert final is not None and [final.width, final.height] == args.size, 'Default output is not the Game View'

    result = {'actions': len(actions), 'draws': len(draws), 'scene_draws': len(scene_draws),
              'scene_mesh_draws': len(meshes), 'buffers': len(controller.GetBuffers()),
              'textures': len(textures), 'markers': [a.customName for a in actions if a.flags & rd.ActionFlags.PushMarker],
              'sample_pipelines': [], 'images': [], 'default_output': str(presents[-1].copyDestination),
              'default_output_size': [final.width, final.height] if final is not None else None}
    if export:
        result['event_list'] = [{'eid': a.eventId, 'name': a.GetName(structured), 'flags': str(a.flags),
                                 'count': a.numIndices, 'instances': a.numInstances,
                                 'outputs': [str(r) for r in a.outputs if r != rd.ResourceId.Null()]} for a in actions]
    samples = [meshes[0], meshes[len(meshes)//2], scene_draws[-1]]
    for action in samples:
        controller.SetFrameEvent(action.eventId, True)
        state = controller.GetMetalPipelineState()
        assert state.valid and not state.computeActive and state.eventId == action.eventId
        assert state.count == action.numIndices and state.instances == action.numInstances
        assert state.vertex.function != rd.ResourceId.Null() and state.vertex.entryPoint
        assert state.rasterizer.viewport.width > 0
        result['sample_pipelines'].append({'eid': action.eventId, 'vertex': state.vertex.entryPoint,
             'fragment': state.fragment.entryPoint, 'count': state.count, 'instances': state.instances,
             'samples': state.sampleCount, 'indexed': state.indexed,
             'attachments': [{'name': t.name, 'texture': str(t.resource), 'resolve': str(t.resolveResource),
                              'load': t.loadAction, 'store': t.storeAction} for t in state.attachments],
             'vertex_buffers': len(state.vertex.buffers), 'fragment_textures': len(state.fragment.textures)})
    controller.SetFrameEvent(actions[-1].eventId, True)
    first = {}
    for texture in candidates:
        data = bytes(controller.GetTextureData(texture.resourceId, rd.Subresource()))
        assert data, 'Empty resolved color texture ' + str(texture.resourceId)
        stride = max(4, (len(data)//4096)//4*4)
        colors = len(set(data[i:i+4] for i in range(0, len(data), stride)))
        first[str(texture.resourceId)] = hashlib.sha256(data).hexdigest()
        item = {'id': str(texture.resourceId), 'format': texture.format.Name(), 'samples': texture.msSamp,
                'sha256': first[str(texture.resourceId)], 'bytes': len(data), 'sampled_colors': colors}
        if export:
            save = rd.TextureSave(); save.resourceId = texture.resourceId; save.destType = rd.FileType.PNG
            save.alpha = rd.AlphaMapping.Discard
            png = args.report.resolve().with_name(args.report.stem + '-' + str(texture.resourceId).replace('ResourceId::','') + '.png')
            status = controller.SaveTexture(save, str(png)); assert status, str(status)
            item['image'] = str(png)
        result['images'].append(item)
    assert any(i['sampled_colors'] > 100 for i in result['images']), 'Scene image appears blank'
    controller.SetFrameEvent(samples[0].eventId, True)
    controller.SetFrameEvent(actions[-1].eventId, True)
    for texture in candidates:
        data = bytes(controller.GetTextureData(texture.resourceId, rd.Subresource()))
        assert hashlib.sha256(data).hexdigest() == first[str(texture.resourceId)], 'Replay image changed for ' + str(texture.resourceId)
    result['repeat_match'] = True
    return result

try:
    file = rd.OpenCaptureFile()
    status = file.OpenFile(str(args.capture.resolve()), '', None); assert status, str(status)
    status, controller = file.OpenCapture(rd.ReplayOptions(), None); assert status, str(status)
    report['source'] = check(True)
    controller.Shutdown(); controller = None
    if args.save_as:
        destination = args.save_as.resolve(); destination.parent.mkdir(parents=True, exist_ok=True)
        status = file.Convert(str(destination), 'rdc', None); assert status, str(status)
        file.Shutdown(); file = rd.OpenCaptureFile()
        status = file.OpenFile(str(destination), '', None); assert status, str(status)
        status, controller = file.OpenCapture(rd.ReplayOptions(), None); assert status, str(status)
        report['saved'] = {'path': str(destination), 'bytes': destination.stat().st_size, 'replay': check()}
        assert [i['sha256'] for i in report['source']['images']] == [i['sha256'] for i in report['saved']['replay']['images']], 'Saved capture image differs'
    report['success'] = True
except Exception as error:
    report['error'] = str(error); failed = True
finally:
    if controller: controller.Shutdown()
    if file: file.Shutdown()
    native = Path(rd.GetLogFile())
    log = native.read_bytes() if native.is_file() else b''
    rd.ShutdownReplay()
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.with_suffix('.native.log').write_bytes(log)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps({k:v for k,v in report.items() if k not in ['source', 'saved']}, ensure_ascii=False))
raise SystemExit(1 if failed else 0)
