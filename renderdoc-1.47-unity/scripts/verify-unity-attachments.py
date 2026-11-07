#!/usr/bin/env python3
"""Verify intermediate Unity RT/DS data, sample selection and actual Texture Viewer output."""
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
parser.add_argument('--all-draws', action='store_true')
parser.add_argument('--save-as', type=Path)
args = parser.parse_args()
build, _, _ = configure_environment()
sys.path.insert(0, str(build / 'lib'))
import renderdoc as rd

def walk(actions):
    for action in actions:
        yield action
        yield from walk(action.children)

def png(path, width, height, rgb):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind+data) & 0xffffffff)
    raw = b''.join(b'\0'+rgb[y*width*3:(y+1)*width*3] for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,2,0,0,0))+
                     chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b''))

rd.InitialiseReplay(rd.GlobalEnvironment(), [])
args.report.parent.mkdir(parents=True, exist_ok=True)
rd.SetDebugLogFile(str(args.report.resolve().with_suffix('.native.log.runtime')))
file = controller = output = None
report = {'capture': str(args.capture.resolve()), 'build': str(build), 'draws': [], 'displays': []}
failed = False
try:
    file = rd.OpenCaptureFile(); status = file.OpenFile(str(args.capture.resolve()), '', None); assert status, str(status)
    status, controller = file.OpenCapture(rd.ReplayOptions(), None); assert status, str(status)
    textures = {t.resourceId:t for t in controller.GetTextures()}
    draws = [a for a in walk(controller.GetRootActions()) if a.flags & rd.ActionFlags.Drawcall]
    assert draws
    selected = draws if args.all_draws else draws[::max(1,len(draws)//16)]
    report['total_draws'] = len(draws)
    for index, action in enumerate(selected):
        controller.SetFrameEvent(action.eventId, True)
        state = controller.GetPipelineState()
        attachments = [('RT'+str(i), b) for i,b in enumerate(state.GetOutputTargets())]
        attachments += [('DS', state.GetDepthTarget())]
        result = {'eid': action.eventId, 'attachments': []}
        for name, binding in attachments:
            if binding.resource == rd.ResourceId.Null():
                continue
            texture = textures[binding.resource]
            sub = rd.Subresource(); sub.mip = binding.firstMip; sub.slice = binding.firstSlice
            data = bytes(controller.GetTextureData(binding.resource, sub))
            assert data, f'Empty {name} EID {action.eventId} {binding.resource}'
            result['attachments'].append({'slot':name,'id':str(binding.resource),'format':texture.format.Name(),
                 'size':[texture.width,texture.height],'samples':texture.msSamp,'bytes':len(data),
                 'sha256':hashlib.sha256(data).hexdigest()})
        assert result['attachments'], f'No attachment at draw {action.eventId}'
        report['draws'].append(result)
        if (index+1)%50 == 0:
            print(f'Checked {index+1}/{len(selected)} draws', flush=True)
    report['attachment_reads'] = sum(len(a['attachments']) for a in report['draws'])
    # Render to the same replay output interface used by Texture Viewer, not just SaveTexture.
    output = controller.CreateOutput(rd.CreateHeadlessWindowingData(256,256), rd.ReplayOutputType.Texture)
    scene = [a for a in draws if any(r in textures and textures[r].msSamp > 1 for r in a.outputs)]
    assert scene, 'No multisample scene draws'
    checkpoints = [scene[0],scene[len(scene)//2],scene[-1]]
    reference = {}
    for action in checkpoints:
        controller.SetFrameEvent(action.eventId, True)
        state = controller.GetPipelineState()
        targets = [('RT',state.GetOutputTargets()[0]),('DS',state.GetDepthTarget())]
        for name, binding in targets:
            if binding.resource == rd.ResourceId.Null(): continue
            texture = textures[binding.resource]
            for sample in [0,1,0xffffffff] if texture.msSamp > 1 else [0]:
                sub = rd.Subresource(); sub.mip=binding.firstMip; sub.slice=binding.firstSlice; sub.sample=sample
                raw = bytes(controller.GetTextureData(binding.resource, sub)); assert raw
                digest = hashlib.sha256(raw).hexdigest(); reference[(action.eventId,name,sample)] = (binding.resource,digest)
                low,high = controller.GetMinMax(binding.resource,sub,rd.CompType.Typeless)
                modes = ['Depth','Stencil'] if name=='DS' else ['RGB']
                for mode in modes:
                    cfg=rd.TextureDisplay(); cfg.resourceId=binding.resource; cfg.subresource=sub
                    cfg.scale=min(256/texture.width,256/texture.height); cfg.backgroundColor=rd.FloatVector(0.1,0.1,0.1,1)
                    cfg.red=mode!='Stencil'; cfg.green=mode in ('RGB','Stencil'); cfg.blue=mode=='RGB'; cfg.alpha=False
                    channel=1 if mode=='Stencil' else 0
                    if name=='DS':
                        cfg.rangeMin=low.floatValue[channel]; cfg.rangeMax=high.floatValue[channel]
                        if cfg.rangeMax<=cfg.rangeMin: cfg.rangeMin=0;cfg.rangeMax=1
                    output.SetTextureDisplay(cfg);output.Display()
                    rendered=bytes(output.ReadbackOutputTexture()); assert len(rendered)==256*256*3
                    colors=len(set(rendered[i:i+3] for i in range(0,len(rendered),3)))
                    if mode=='RGB': assert colors>16, f'Blank RT display at {action.eventId}'
                    if mode=='Depth' and high.floatValue[0]>low.floatValue[0]:
                        assert colors>4, f'Blank depth display at {action.eventId}'
                    path=args.report.resolve().with_name(args.report.stem+f'-e{action.eventId}-{mode}-s{sample}.png')
                    png(path,256,256,rendered)
                    pixel=controller.PickPixel(binding.resource,texture.width//2,texture.height//2,sub,rd.CompType.Typeless)
                    histogram=controller.GetHistogram(binding.resource,sub,rd.CompType.Typeless,0,1,[mode!='Stencil',mode=='Stencil',False,False])
                    assert len(histogram)==256
                    report['displays'].append({'eid':action.eventId,'mode':mode,'sample':sample,'resource':str(binding.resource),
                       'pixel':list(pixel.floatValue),'min':list(low.floatValue),'max':list(high.floatValue),
                       'output_sha256':hashlib.sha256(rendered).hexdigest(),'output_colors':len(set(rendered[i:i+3] for i in range(0,len(rendered),3))),
                       'image':str(path)})
    output.Shutdown(); output=None
    # Return backwards/forwards across render passes and confirm intermediate contents are rebuilt.
    for (eid,name,sample),(resource,digest) in reversed(list(reference.items())):
        controller.SetFrameEvent(eid,True);sub=rd.Subresource();sub.sample=sample
        assert hashlib.sha256(bytes(controller.GetTextureData(resource,sub))).hexdigest()==digest, f'Event repeat mismatch {eid} {name} sample {sample}'
    report['repeat_match']=True
    if args.save_as:
        controller.Shutdown();controller=None
        args.save_as.resolve().parent.mkdir(parents=True,exist_ok=True)
        status=file.Convert(str(args.save_as.resolve()),'rdc',None);assert status,str(status)
        file.Shutdown();file=rd.OpenCaptureFile();assert file.OpenFile(str(args.save_as.resolve()),'',None)
        status,controller=file.OpenCapture(rd.ReplayOptions(),None);assert status,str(status)
        for (eid,name,sample),(resource,digest) in reference.items():
            controller.SetFrameEvent(eid,True);sub=rd.Subresource();sub.sample=sample
            assert hashlib.sha256(bytes(controller.GetTextureData(resource,sub))).hexdigest()==digest, f'Save/load mismatch {eid} {name}'
        report['saved']={'path':str(args.save_as.resolve()),'intermediate_attachment_hashes_match':True}
    report['success']=True
except Exception as error:
    report['error']=str(error);failed=True
finally:
    if output:output.Shutdown()
    if controller:controller.Shutdown()
    if file:file.Shutdown()
    log=Path(rd.GetLogFile());native=log.read_bytes() if log.is_file() else b''
    rd.ShutdownReplay();args.report.with_suffix('.native.log').write_bytes(native)
    args.report.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps({k:v for k,v in report.items() if k not in ('draws','displays')},ensure_ascii=False),flush=True)
raise SystemExit(1 if failed else 0)
