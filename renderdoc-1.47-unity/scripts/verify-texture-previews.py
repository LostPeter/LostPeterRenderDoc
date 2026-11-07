#!/usr/bin/env python3
"""Exercise pipeline texture subresources through the same small replay output as Resource Inspector."""
import argparse
import hashlib
import json
import sys
from pathlib import Path
from workspace import configure_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture', type=Path)
parser.add_argument('--event', type=int)
parser.add_argument('--report', type=Path, required=True)
args = parser.parse_args()
build, _, _ = configure_environment()
sys.path.insert(0, str(build / 'lib'))
import renderdoc as rd

def walk(actions):
    for action in actions:
        yield action
        yield from walk(action.children)

rd.InitialiseReplay(rd.GlobalEnvironment(), [])
cap = controller = output = None
report = {'capture': str(args.capture.resolve()), 'build': str(build), 'textures': []}
try:
    cap = rd.OpenCaptureFile()
    assert cap.OpenFile(str(args.capture.resolve()), '', None)
    status, controller = cap.OpenCapture(rd.ReplayOptions(), None)
    assert status, str(status)
    actions = list(walk(controller.GetRootActions()))
    event = args.event
    if event is None:
        candidates = [a for a in actions if a.flags & rd.ActionFlags.Dispatch]
        if not candidates:
            candidates = [a for a in actions if a.flags & rd.ActionFlags.Drawcall]
        assert candidates
        event = candidates[0].eventId
    controller.SetFrameEvent(event, True)
    report.update(api=str(controller.GetAPIProperties().pipelineType), event=event)
    textures = {t.resourceId: t for t in controller.GetTextures()}
    report['available_types'] = sorted(set(str(t.type) for t in textures.values()))
    resources = {}
    if controller.GetAPIProperties().pipelineType == rd.GraphicsAPI.Metal:
        state = controller.GetMetalPipelineState()
        for name in ['vertex', 'fragment', 'compute']:
            for binding in getattr(state, name).textures:
                if binding.resource in textures:
                    resources.setdefault(binding.resource, []).append(f'{name}[{binding.slot}]')
    else:
        for texture in list(textures.values())[:8]:
            resources[texture.resourceId] = ['resource']
    assert resources, 'No bound textures at event'
    output = controller.CreateOutput(rd.CreateHeadlessWindowingData(640, 180), rd.ReplayOutputType.Texture)
    for rid, bindings in resources.items():
        tex = textures[rid]
        item = dict(id=str(rid), bindings=bindings, type=str(tex.type), mips=tex.mips,
                    layers=tex.arraysize, depth=tex.depth, samples=tex.msSamp, subresources=[])
        for mip in sorted(set([0, tex.mips - 1])):
            slices = max(1, tex.depth >> mip) if tex.type == rd.TextureType.Texture3D else max(1, tex.arraysize)
            for sl in sorted(set([0, slices - 1])):
                sub = rd.Subresource(mip, sl, 0)
                cfg = rd.TextureDisplay()
                cfg.resourceId, cfg.subresource, cfg.scale, cfg.alpha = rid, sub, -1.0, False
                raw = bytes(controller.GetTextureData(rid, sub))
                assert raw, f'Empty texture data {rid}/{mip}/{sl}'
                output.SetTextureDisplay(cfg)
                output.Display()
                rgb = bytes(output.ReadbackOutputTexture())
                assert len(rgb) == 640 * 180 * 3
                output.SetTextureDisplay(cfg)
                output.Display()
                assert bytes(output.ReadbackOutputTexture()) == rgb, f'Preview repeat mismatch {rid}'
                item['subresources'].append(dict(mip=mip, slice=sl, raw_bytes=len(raw),
                                                rgb_sha256=hashlib.sha256(rgb).hexdigest(),
                                                rgb_max=max(rgb)))
        report['textures'].append(item)
    report['passed'] = True
finally:
    if output: output.Shutdown()
    if controller: controller.Shutdown()
    if cap: cap.Shutdown()
    rd.ShutdownReplay()
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2)+'\n')
print(json.dumps({'passed': True, 'api': report['api'], 'textures': len(report['textures']),
                  'subresources': sum(len(t['subresources']) for t in report['textures'])}))
