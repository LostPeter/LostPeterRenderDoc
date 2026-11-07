#!/usr/bin/env python3
"""Compare R11G11B10 Bloom display against an independent CPU decode, gamma and range reference."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import zlib
from workspace import configure_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture', type=Path)
parser.add_argument('--report', type=Path, required=True)
args = parser.parse_args()
build, _, _ = configure_environment()
sys.path.insert(0, str(build / 'lib'))
import renderdoc as rd


def walk(actions, parents=()):
    for action in actions:
        yield action, parents
        yield from walk(action.children, parents + (action.customName,))


def decode_unsigned_float(value, mantissa_bits):
    exponent, mantissa = value >> mantissa_bits, value & ((1 << mantissa_bits) - 1)
    assert exponent != 31, 'Non-finite HDR value'
    if exponent == 0:
        return math.ldexp(mantissa, -14 - mantissa_bits)
    return math.ldexp(1 + mantissa / (1 << mantissa_bits), exponent - 15)


def srgb(value):
    return value * 12.92 if value <= 0.0031308 else 1.055 * value ** (1 / 2.4) - 0.055


def png(path, width, height, rgb):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
    rows = b''.join(b'\0' + rgb[y*width*3:(y+1)*width*3] for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) +
                     chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


args.report = args.report.resolve()
args.report.parent.mkdir(parents=True, exist_ok=True)
report = {'capture': str(args.capture.resolve()), 'build': str(build), 'draws': [], 'success': False}
rd.InitialiseReplay(rd.GlobalEnvironment(), [])
file = controller = output = None
try:
    file = rd.OpenCaptureFile()
    status = file.OpenFile(str(args.capture.resolve()), '', None)
    assert status, str(status)
    status, controller = file.OpenCapture(rd.ReplayOptions(), None)
    assert status, str(status)
    assert controller.GetAPIProperties().pipelineType == rd.GraphicsAPI.Metal
    textures = {t.resourceId: t for t in controller.GetTextures()}
    draws = [a for a, parents in walk(controller.GetRootActions())
             if a.flags & rd.ActionFlags.Drawcall and 'Bloom' in parents]
    assert draws, 'No Bloom draws'
    for action in draws:
        controller.SetFrameEvent(action.eventId, True)
        binding = controller.GetPipelineState().GetOutputTargets()[0]
        texture = textures[binding.resource]
        assert texture.format.type == rd.ResourceFormatType.R11G11B10, texture.format.Name()
        sub = rd.Subresource()
        sub.mip, sub.slice = binding.firstMip, binding.firstSlice
        width, height = max(1, texture.width >> sub.mip), max(1, texture.height >> sub.mip)
        assert texture.msSamp == 1, 'This verifier expects single-sample Bloom outputs'
        raw = bytes(controller.GetTextureData(binding.resource, sub))
        assert len(raw) == width * height * 4
        # Metal RG11B10Float and GL R11F_G11F_B10F use low R11, middle G11, high B10.
        decoded = [(decode_unsigned_float(v & 2047, 6), decode_unsigned_float(v >> 11 & 2047, 6),
                    decode_unsigned_float(v >> 22, 5)) for (v,) in struct.iter_unpack('<I', raw)]
        low = [min(p[i] for p in decoded) for i in range(3)]
        high = [max(p[i] for p in decoded) for i in range(3)]
        actual_low, actual_high = controller.GetMinMax(binding.resource, sub, rd.CompType.Typeless)
        assert list(actual_low.floatValue[:3]) == low
        assert list(actual_high.floatValue[:3]) == high
        # Check native values through GL proxy pixel inspection as well as CPU min/max.
        for index in sorted({0, len(decoded)//2, len(decoded)-1} |
                            {max(range(len(decoded)), key=lambda k: decoded[k][i]) for i in range(3)}):
            pixel = controller.PickPixel(binding.resource, index % width, index // width, sub, rd.CompType.Typeless)
            assert max(abs(pixel.floatValue[i] - decoded[index][i]) for i in range(3)) < 1e-6
        result = {'eid': action.eventId, 'resource': str(binding.resource), 'size': [width, height],
                  'min_rgb': low, 'max_rgb': high, 'sha256': hashlib.sha256(raw).hexdigest(), 'displays': []}
        output = controller.CreateOutput(rd.CreateHeadlessWindowingData(width, height), rd.ReplayOutputType.Texture)
        for name, override, black, white in [('default', True, 0., 1.), ('linear', False, 0., 1.),
                                              ('fit', True, min(low), max(high)),
                                              ('linear-fit', False, min(low), max(high))]:
            assert white > black, 'Constant Bloom output: inspect separately'
            cfg = rd.TextureDisplay()
            cfg.resourceId, cfg.subresource, cfg.scale = binding.resource, sub, 1
            cfg.alpha, cfg.linearDisplayAsGamma = False, override
            cfg.rangeMin, cfg.rangeMax = black, white
            output.SetTextureDisplay(cfg)
            output.Display()
            rgb = bytes(output.ReadbackOutputTexture())
            assert len(rgb) == width * height * 3
            max_error = 0
            for index, pixel in enumerate(decoded):
                for channel in range(3):
                    value = min(1., max(0., (pixel[channel] - black) / (white - black)))
                    # Gamma override displays linear numeric data directly as gamma bytes.
                    expected = round(255 * (value if override else srgb(value)))
                    max_error = max(max_error, abs(rgb[index*3+channel] - expected))
            assert max_error <= 2, f'EID {action.eventId} {name}: display error {max_error}/255'
            image = args.report.with_name(args.report.stem + f'-e{action.eventId}-{name}.png')
            png(image, width, height, rgb)
            result['displays'].append({'mode': name, 'gamma_override': override, 'range': [black, white],
                                       'max_byte_error': max_error, 'max_rgb_bytes': [max(rgb[i::3]) for i in range(3)],
                                       'image': str(image)})
        output.Shutdown()
        output = None
        assert bytes(controller.GetTextureData(binding.resource, sub)) == raw, 'Display changed native texture'
        report['draws'].append(result)
    report['success'] = True
except Exception as error:
    report['error'] = str(error)
finally:
    if output:
        output.Shutdown()
    if controller:
        controller.Shutdown()
    if file:
        file.Shutdown()
    rd.ShutdownReplay()
    args.report.write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps({'success': report['success'], 'bloom_draws': len(report['draws']),
                  'report': str(args.report), 'error': report.get('error')}, indent=2))
raise SystemExit(0 if report['success'] else 1)
