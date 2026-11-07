#!/usr/bin/env python3
"""Verify LostPeterMetal texture-copy compute output, event state and saved RDC reload."""
import argparse
import hashlib
import json
import random
import struct
import sys
from pathlib import Path
from workspace import configure_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture', type=Path)
parser.add_argument('--report', type=Path, required=True)
parser.add_argument('--save-as', type=Path)
args = parser.parse_args()
build, _, _ = configure_environment()
sys.path.insert(0, str(build / 'lib'))
import renderdoc as rd

rd.InitialiseReplay(rd.GlobalEnvironment(), [])
args.report.parent.mkdir(parents=True, exist_ok=True)
rd.SetDebugLogFile(str(args.report.resolve().with_suffix('.native.log')))
report = {'capture': str(args.capture.resolve()), 'build': str(build)}
file = None
controller = None
failed = False

def walk(items):
    for item in items:
        yield item
        yield from walk(item.children)

def texture_data(resource, layer=0, mip=0):
    sub = rd.Subresource()
    sub.slice = layer
    sub.mip = mip
    return bytes(controller.GetTextureData(resource, sub))

def check_dispatch(action):
    controller.SetFrameEvent(action.eventId, True)
    state = controller.GetMetalPipelineState()
    assert state.valid and state.computeActive and state.eventId == action.eventId
    assert state.compute.entryPoint == 'computeMain'
    assert state.threadsPerThreadgroup == [8, 8, 1]
    assert not state.dispatchUsesThreads
    assert list(action.dispatchDimension) == list(state.dispatchSize)
    assert list(action.dispatchThreadsDimension) == list(state.threadsPerThreadgroup)
    common = controller.GetPipelineState()
    assert common.GetComputePipelineObject() == state.pipeline
    assert common.GetShader(rd.ShaderStage.Compute) == state.compute.function
    assert common.GetGraphicsPipelineObject() == rd.ResourceId.Null()
    assert not common.GetOutputTargets()
    bindings = {b.slot: b for b in state.compute.textures}
    assert 0 in bindings and 1 in bindings
    textures = {t.resourceId: t for t in controller.GetTextures()}
    source = textures[bindings[0].resource]
    target = textures[bindings[1].resource]
    assert target.width == state.dispatchSize[0] * 8
    assert target.height == state.dispatchSize[1] * 8
    assert source.format.Name().startswith('R8G8B8A8')
    assert target.format.Name() == 'R8G8B8A8_UNORM'
    uniform = next(b for b in state.compute.buffers if b.slot == 0)
    data = bytes(controller.GetBufferData(uniform.buffer.resourceId, uniform.buffer.byteOffset, 64))
    assert len(data) == 64
    params = struct.unpack('<16f', data)
    width, height, mip, encode_srgb = map(int, params[:4])
    offset_x, offset_y = map(int, params[4:6])
    indices = list(map(int, params[8:12]))
    output = texture_data(target.resourceId)
    assert len(output) == target.width * target.height * 4
    inputs = {}
    random_points = random.Random(4712 + action.eventId)
    points = {(x, y) for x in [0, target.width // 2 - 1, target.width // 2, target.width - 1]
              for y in [0, target.height // 2 - 1, target.height // 2, target.height - 1]}
    points.update((random_points.randrange(target.width), random_points.randrange(target.height))
                  for _ in range(1024))
    def linear(v):
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    def srgb(v):
        return v * 12.92 if v <= 0.0031308 else 1.055 * max(v, 0) ** (1 / 2.4) - 0.055
    max_error = 0
    for x, y in points:
        if source.arraysize > 1:
            quadrant = (1 if x >= width else 0) + (2 if y >= height else 0)
            layer, level = indices[quadrant], 0
            sx, sy = x % width, y % height
            inside = True
        else:
            layer, level = 0, mip
            sx, sy = x - offset_x, y - offset_y
            inside = 0 <= sx < width and 0 <= sy < height
        if inside:
            key = (layer, level)
            if key not in inputs:
                inputs[key] = texture_data(source.resourceId, layer, level)
            source_width = max(1, source.width >> level)
            pixel = inputs[key][(sy * source_width + sx) * 4: (sy * source_width + sx) * 4 + 4]
            assert len(pixel) == 4
            expected = [channel / 255 for channel in pixel]
            if 'SRGB' in source.format.Name():
                expected[:3] = [linear(v) for v in expected[:3]]
            if encode_srgb:
                expected[:3] = [srgb(v) for v in expected[:3]]
        else:
            expected = params[12:16]
        actual = output[(y * target.width + x) * 4: (y * target.width + x) * 4 + 4]
        for channel, value in zip(actual, expected):
            error = abs(channel - round(min(1, max(0, value)) * 255))
            max_error = max(max_error, error)
            assert error <= 2, (action.eventId, x, y, channel, value, error)
    # Compute resources must be visible through common descriptor access as well as the CS page.
    accesses = controller.GetDescriptorAccess()
    assert any(a.stage == rd.ShaderStage.Compute and a.type == rd.DescriptorType.ReadWriteImage for a in accesses)
    return {'eid': action.eventId, 'pipeline': str(state.pipeline), 'entry': state.compute.entryPoint,
            'groups': list(state.dispatchSize), 'threads': list(state.threadsPerThreadgroup),
            'source': str(source.resourceId), 'target': str(target.resourceId),
            'source_format': source.format.Name(), 'source_layers': source.arraysize,
            'target_size': [target.width, target.height], 'uniforms': list(params),
            'cpu_reference_pixels': len(points), 'max_channel_error': max_error,
            'sha256': hashlib.sha256(output).hexdigest()}

try:
    file = rd.OpenCaptureFile()
    assert file.OpenFile(str(args.capture.resolve()), '', None)
    status, controller = file.OpenCapture(rd.ReplayOptions(), None)
    assert status and controller, str(status)
    assert controller.GetAPIProperties().pipelineType == rd.GraphicsAPI.Metal
    actions = list(walk(controller.GetRootActions()))
    dispatches = [a for a in actions if a.flags & rd.ActionFlags.Dispatch]
    draws = [a for a in actions if a.flags & rd.ActionFlags.Drawcall]
    assert len(dispatches) >= 2 and draws
    report['dispatches'] = [check_dispatch(a) for a in dispatches]
    # Visit a graphics event and return to each dispatch: no stale state across encoder types.
    controller.SetFrameEvent(draws[-1].eventId, True)
    assert not controller.GetMetalPipelineState().computeActive
    report['repeated_dispatches'] = [check_dispatch(a) for a in dispatches]
    assert [x['sha256'] for x in report['dispatches']] == [x['sha256'] for x in report['repeated_dispatches']]
    report['draw_count'] = len(draws)
    report['repeat_match'] = True
    if args.save_as:
        destination = args.save_as.resolve()
        assert destination != args.capture.resolve()
        assert not destination.exists(), 'Refusing to overwrite saved capture'
        status = file.Convert(str(destination), 'rdc', None)
        assert status, str(status)
        controller.Shutdown(); controller = None
        file.Shutdown(); file = rd.OpenCaptureFile()
        assert file.OpenFile(str(destination), '', None)
        status, controller = file.OpenCapture(rd.ReplayOptions(), None)
        assert status and controller, str(status)
        saved_dispatches = [a for a in walk(controller.GetRootActions()) if a.flags & rd.ActionFlags.Dispatch]
        assert len(saved_dispatches) == len(dispatches)
        reloaded = [check_dispatch(a) for a in saved_dispatches]
        assert [x['sha256'] for x in reloaded] == [x['sha256'] for x in report['dispatches']]
        report['save_reload'] = {'path': str(destination), 'bytes': destination.stat().st_size,
                                 'dispatches': reloaded, 'hashes_match': True}
    report['success'] = True
except Exception as error:
    failed = True
    report['error'] = repr(error)
finally:
    if controller: controller.Shutdown()
    if file: file.Shutdown()
    rd.ShutdownReplay()
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)
raise SystemExit(1 if failed else 0)
