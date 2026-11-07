#!/usr/bin/env python3
"""Check Unity postprocess draw inspection against completed submissions, repeats and saved captures."""
import argparse
import hashlib
import json
import struct
import sys
import zlib
from pathlib import Path
from workspace import configure_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture', type=Path)
parser.add_argument('--report', type=Path, required=True)
parser.add_argument('--save-as', type=Path)
parser.add_argument('--require-nonblack', action='store_true', help='For the bright test_grass scene only')
args = parser.parse_args()
build, _, _ = configure_environment()
sys.path.insert(0, str(build / 'lib'))
import renderdoc as rd


def walk(actions, parents=()):
    for action in actions:
        yield action, parents
        yield from walk(action.children, parents + (action.customName,))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def png(path, width, height, rgb):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
    rows = b''.join(b'\0' + rgb[y*width*3:(y+1)*width*3] for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) +
                     chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


args.report = args.report.resolve()
args.report.parent.mkdir(parents=True, exist_ok=True)
rd.InitialiseReplay(rd.GlobalEnvironment(), [])
rd.SetDebugLogFile(str(args.report.with_suffix('.native.log.runtime')))
report = {'capture': str(args.capture.resolve()), 'build': str(build)}
file = controller = output = None
failed = False
try:
    file = rd.OpenCaptureFile()
    status = file.OpenFile(str(args.capture.resolve()), '', None)
    assert status, str(status)
    status, controller = file.OpenCapture(rd.ReplayOptions(), None)
    assert status, str(status)
    assert controller.GetAPIProperties().pipelineType == rd.GraphicsAPI.Metal
    actions = list(walk(controller.GetRootActions()))
    draws = [a for a, parents in actions if a.flags & rd.ActionFlags.Drawcall]
    post = [a for a, parents in actions if a.flags & rd.ActionFlags.Drawcall and
            any('PostProcess' in p or p == 'Bloom' for p in parents)]
    assert post, 'No postprocess draws in capture'
    textures = {t.resourceId: t for t in controller.GetTextures()}
    last_writer = {rid: a.eventId for a in draws for rid in a.outputs if rid != rd.ResourceId.Null()}
    presented = {a.copyDestination for a, parents in actions if a.flags & rd.ActionFlags.Present}
    controller.SetFrameEvent(actions[-1][0].eventId, True)
    references = {}
    for a in post:
        for rid in a.outputs:
            if rid != rd.ResourceId.Null() and rid not in references:
                references[rid] = digest(bytes(controller.GetTextureData(rid, rd.Subresource())))
    output = controller.CreateOutput(rd.CreateHeadlessWindowingData(480, 270), rd.ReplayOutputType.Texture)
    snapshots = {}
    report['draws'] = []
    for action in post:
        controller.SetFrameEvent(action.eventId, True)
        state = controller.GetPipelineState()
        result = {'eid': action.eventId, 'targets': []}
        for binding in state.GetOutputTargets():
            rid = binding.resource
            if rid == rd.ResourceId.Null():
                continue
            texture = textures[rid]
            sub = rd.Subresource()
            sub.mip, sub.slice = binding.firstMip, binding.firstSlice
            raw = bytes(controller.GetTextureData(rid, sub))
            assert raw, f'Empty output at EID {action.eventId}'
            low, high = controller.GetMinMax(rid, sub, rd.CompType.Typeless)
            if args.require_nonblack:
                assert max(high.floatValue[:3]) > 0, f'Black bright-scene postprocess at {action.eventId}'
            final_write = last_writer[rid] == action.eventId
            if final_write:
                assert digest(raw) == references[rid], f'Partial vs submitted mismatch at {action.eventId} {rid}'
            snapshots[(action.eventId, rid)] = (sub, digest(raw))
            cfg = rd.TextureDisplay()
            cfg.resourceId, cfg.subresource = rid, sub
            cfg.scale = min(480/texture.width, 270/texture.height)
            cfg.alpha = False
            cfg.flipY = rid not in presented
            output.SetTextureDisplay(cfg)
            output.Display()
            rgb = bytes(output.ReadbackOutputTexture())
            assert len(rgb) == 480*270*3
            image = args.report.with_name(args.report.stem + f'-e{action.eventId}.png')
            png(image, 480, 270, rgb)
            result['targets'].append({'id': str(rid), 'size': [texture.width, texture.height],
                                     'min': list(low.floatValue), 'max': list(high.floatValue),
                                     'sha256': digest(raw), 'last_write_matches_completed_submit': final_write,
                                     'image': str(image)})
        report['draws'].append(result)
    for (eid, rid), (sub, expected) in reversed(list(snapshots.items())):
        controller.SetFrameEvent(eid, True)
        assert digest(bytes(controller.GetTextureData(rid, sub))) == expected, f'Repeat mismatch {eid}'
    report['repeat_match'] = True
    output.Shutdown()
    output = None
    if args.save_as:
        destination = args.save_as.resolve()
        assert destination != args.capture.resolve() and not destination.exists()
        destination.parent.mkdir(parents=True, exist_ok=True)
        controller.Shutdown()
        controller = None
        status = file.Convert(str(destination), 'rdc', None)
        assert status, str(status)
        file.Shutdown()
        file = rd.OpenCaptureFile()
        assert file.OpenFile(str(destination), '', None)
        status, controller = file.OpenCapture(rd.ReplayOptions(), None)
        assert status, str(status)
        for (eid, rid), (sub, expected) in snapshots.items():
            controller.SetFrameEvent(eid, True)
            assert digest(bytes(controller.GetTextureData(rid, sub))) == expected, f'Save/load mismatch {eid}'
        report['save_reload'] = {'path': str(destination), 'all_postprocess_hashes_match': True}
    report['postprocess_draws'] = len(post)
    report['submitted_reference_matches'] = sum(t['last_write_matches_completed_submit'] for d in report['draws'] for t in d['targets'])
    report['success'] = True
except Exception as error:
    report['error'] = str(error)
    report['success'] = False
    failed = True
finally:
    if output:
        output.Shutdown()
    if controller:
        controller.Shutdown()
    if file:
        file.Shutdown()
    rd.ShutdownReplay()
    args.report.write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps({k: v for k, v in report.items() if k != 'draws'}, indent=2))
raise SystemExit(1 if failed else 0)
