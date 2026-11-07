#!/usr/bin/env python3
"""Verify LostPeterOpenGL opengl_003_texture final blit, reflection and RDC save/reload."""
import argparse
import hashlib
import json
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

args.report = args.report.resolve()
args.report.parent.mkdir(parents=True, exist_ok=True)
report = {'capture': str(args.capture.resolve()), 'build': str(build)}
rd.InitialiseReplay(rd.GlobalEnvironment(), [])
rd.SetDebugLogFile(str(args.report.with_suffix('.native.log')) + '.runtime')
file = controller = None
failed = False


def walk(actions):
    for action in actions:
        yield action
        yield from walk(action.children)


def check_frame(export_image=False):
    assert controller.GetAPIProperties().pipelineType == rd.GraphicsAPI.OpenGL
    draws = [a for a in walk(controller.GetRootActions()) if a.flags & rd.ActionFlags.Drawcall]
    assert len(draws) >= 2
    snapshots = []
    previous = None
    for action in draws:
        controller.SetFrameEvent(action.eventId, True)
        pipeline = controller.GetPipelineState()
        output = pipeline.GetOutputTargets()[0].resource
        assert output != rd.ResourceId.Null()
        pixels = bytes(controller.GetTextureData(output, rd.Subresource()))
        colors = len({pixels[i:i+4] for i in range(0, len(pixels), 4 * 997)})
        assert colors > 100, f'Blank output at EID {action.eventId}: {colors} sampled colors'
        snapshots.append({'eid': action.eventId, 'output': str(output), 'bytes': len(pixels),
                          'sha256': hashlib.sha256(pixels).hexdigest(), 'sampled_colors': colors})
        if action == draws[-1]:
            assert output != previous[0], 'Expected the final blit to a separate backbuffer'
            assert pixels == previous[1], 'Final backbuffer differs from the completed scene'
        previous = (output, pixels)

    reflection = pipeline.GetShaderReflection(rd.ShaderStage.Vertex)
    assert reflection
    index = next(i for i, cb in enumerate(reflection.constantBlocks)
                 if cb.name == 'CopyBlitObjectConstants')
    cb = reflection.constantBlocks[index]
    descriptor = pipeline.GetConstantBlock(rd.ShaderStage.Vertex, index, 0).descriptor
    assert descriptor.resource != rd.ResourceId.Null()
    data = bytes(controller.GetBufferData(descriptor.resource, descriptor.byteOffset, cb.byteSize))
    assert len(data) == 16
    offset_x, offset_y, scale_x, scale_y = struct.unpack('<4f', data)
    assert abs(scale_x) > 0 and abs(scale_y) > 0, 'Degenerate final fullscreen quad'
    result = {'draws': snapshots, 'final_matches_scene': True,
              'constant_block': {'name': cb.name, 'buffer': str(descriptor.resource),
                                 'offset': [offset_x, offset_y], 'scale': [scale_x, scale_y]}}
    if export_image:
        image = args.report.with_suffix('.png')
        save = rd.TextureSave()
        save.resourceId = output
        save.destType = rd.FileType.PNG
        save.alpha = rd.AlphaMapping.Discard
        assert controller.SaveTexture(save, str(image))
        result['image'] = str(image)

    # Revisit the first event, then the final one: replay must restore initial UBO bindings.
    controller.SetFrameEvent(draws[0].eventId, True)
    controller.SetFrameEvent(draws[-1].eventId, True)
    repeated = bytes(controller.GetTextureData(output, rd.Subresource()))
    assert hashlib.sha256(repeated).hexdigest() == snapshots[-1]['sha256']
    result['repeat_match'] = True
    return result


try:
    file = rd.OpenCaptureFile()
    assert file.OpenFile(str(args.capture.resolve()), '', None)
    status, controller = file.OpenCapture(rd.ReplayOptions(), None)
    assert status and controller, str(status)
    report['frame'] = check_frame(True)
    if args.save_as:
        destination = args.save_as.resolve()
        assert destination != args.capture.resolve() and not destination.exists()
        destination.parent.mkdir(parents=True, exist_ok=True)
        assert file.Convert(str(destination), 'rdc', None)
        controller.Shutdown()
        controller = None
        file.Shutdown()
        file = rd.OpenCaptureFile()
        assert file.OpenFile(str(destination), '', None)
        status, controller = file.OpenCapture(rd.ReplayOptions(), None)
        assert status and controller, str(status)
        reloaded = check_frame()
        # Default framebuffer resources are allocated per replay controller and get fresh IDs.
        assert [(d['eid'], d['bytes'], d['sha256']) for d in reloaded['draws']] == [
            (d['eid'], d['bytes'], d['sha256']) for d in report['frame']['draws']]
        report['save_reload'] = {'path': str(destination), 'bytes': destination.stat().st_size,
                                 'frame': reloaded, 'hashes_match': True}
    report['success'] = True
except Exception as error:
    failed = True
    report['error'] = repr(error)
finally:
    if controller:
        controller.Shutdown()
    if file:
        file.Shutdown()
    active_log = Path(rd.GetLogFile())
    log = active_log.read_bytes() if active_log.exists() else None
    rd.ShutdownReplay()
    if log:
        args.report.with_suffix('.native.log').write_bytes(log)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)
raise SystemExit(1 if failed else 0)
