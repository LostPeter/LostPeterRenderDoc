#!/usr/bin/env python3
"""Verify Metal mesh input/output per shader, instances, point/line images, repeat and save/reload."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import zlib
from workspace import configure_environment

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture',type=Path)
parser.add_argument('--report',type=Path,required=True)
parser.add_argument('--save-as',type=Path)
parser.add_argument('--events',type=int,nargs='+',help='Limit verification to selected draw EIDs')
args=parser.parse_args()
build,_,_=configure_environment(); sys.path.insert(0,str(build/'lib'))
import renderdoc as rd


def walk(actions):
    for a in actions:
        yield a
        yield from walk(a.children)


def png(path,w,h,rgb):
    def chunk(kind,data):
        return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
    rows=b''.join(b'\0'+rgb[y*w*3:(y+1)*w*3] for y in range(h))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+
                     chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b''))


def fit_camera(controller,mesh):
    # Frame the raw position coordinates for this display check, including post-VS clip XYZ.
    raw=bytes(controller.GetBufferData(mesh.vertexResourceId,mesh.vertexByteOffset,mesh.vertexByteSize))
    assert mesh.format.compByteWidth==4 and mesh.format.compType==rd.CompType.Float
    n=mesh.format.compCount
    if mesh.indexResourceId!=rd.ResourceId.Null():
        index_data=bytes(controller.GetBufferData(mesh.indexResourceId,mesh.indexByteOffset,mesh.numIndices*mesh.indexByteStride))
        fmt='<H' if mesh.indexByteStride==2 else '<I'
        vertices={v[0]+mesh.baseVertex for v in struct.iter_unpack(fmt,index_data)
                  if not (mesh.allowRestart and v[0]==mesh.restartIndex)}
    else:
        vertices=range(mesh.numIndices)
    points=[struct.unpack_from('<'+'f'*n,raw,v*mesh.vertexByteStride)[:3] for v in vertices
            if 0<=v*mesh.vertexByteStride and v*mesh.vertexByteStride+n*4<=len(raw)]
    points=[tuple(p)+(0.,)*(3-len(p)) for p in points if all(math.isfinite(x) for x in p)]
    assert points
    low=[min(p[i] for p in points) for i in range(3)]
    high=[max(p[i] for p in points) for i in range(3)]
    camera=rd.InitCamera(rd.CameraType.Arcball)
    camera.SetPosition(*[(low[i]+high[i])/2 for i in range(3)])
    radius=max(high[i]-low[i] for i in range(3))
    camera.SetArcballDistance(max(radius*1.5,0.1))
    camera.SetNearFar(max(radius*0.00001,0.000001),max(radius*10,100))
    return camera


args.report=args.report.resolve(); args.report.parent.mkdir(parents=True,exist_ok=True)
rd.InitialiseReplay(rd.GlobalEnvironment(),[])
file=controller=output=camera=None
report={'capture':str(args.capture.resolve()),'build':str(build),'draws':[],'success':False}
snapshots={}
try:
    file=rd.OpenCaptureFile(); assert file.OpenFile(str(args.capture.resolve()),'',None)
    status,controller=file.OpenCapture(rd.ReplayOptions(),None); assert status,str(status)
    assert controller.GetAPIProperties().pipelineType==rd.GraphicsAPI.Metal
    draws=[a for a in walk(controller.GetRootActions()) if a.flags&rd.ActionFlags.Drawcall
           and (not args.events or a.eventId in args.events)]
    seen=set()
    output=controller.CreateOutput(rd.CreateHeadlessWindowingData(320,240),rd.ReplayOutputType.Mesh)
    for a in draws:
        controller.SetFrameEvent(a.eventId,True)
        state=controller.GetPipelineState()
        shader=state.GetShader(rd.ShaderStage.Vertex)
        # Also cover a real instanced draw if its shader was first seen on an ordinary draw.
        key=(str(shader),bool(a.flags&rd.ActionFlags.Instanced))
        if key in seen:
            continue
        seen.add(key)
        reflection=state.GetShaderReflection(rd.ShaderStage.Vertex)
        assert reflection and reflection.outputSignature, f'No VS reflection at {a.eventId}'
        attrs=state.GetVertexInputs()
        result={'eid':a.eventId,'shader':str(shader),'indices':a.numIndices,'instances':a.numInstances,
                'inputs':[{'name':x.name,'slot':x.vertexBuffer,'offset':x.byteOffset,'format':x.format.Name()} for x in attrs],
                'outputs':[{'name':x.varName,'count':x.compCount,'type':str(x.varType)} for x in reflection.outputSignature],
                'instances_checked':[],'images':[]}
        targets=state.GetOutputTargets()
        attachment=targets[0].resource if targets else state.GetDepthTarget().resource
        original=hashlib.sha256(bytes(controller.GetTextureData(attachment,rd.Subresource()))).hexdigest()
        for instance in sorted({0,a.numInstances-1}):
            mesh=controller.GetPostVSData(instance,0,rd.MeshDataStage.VSOut)
            assert not mesh.status, f'EID {a.eventId}: {mesh.status}'
            assert mesh.vertexResourceId!=rd.ResourceId.Null() and mesh.numIndices==a.numIndices
            raw=bytes(controller.GetBufferData(mesh.vertexResourceId,mesh.vertexByteOffset,mesh.vertexByteSize))
            assert raw and any(raw)
            digest=hashlib.sha256(raw).hexdigest()
            snapshots[(a.eventId,instance)]=digest
            result['instances_checked'].append({'instance':instance,'stride':mesh.vertexByteStride,'bytes':len(raw),'sha256':digest})
            assert hashlib.sha256(bytes(controller.GetTextureData(attachment,rd.Subresource()))).hexdigest()==original
        # Use the original layout/offset and an actual declared position for VS In.
        stages=[('vsout',mesh)]
        positions=[x for x in attrs if x.used and 'POS' in x.name.upper() and not x.perInstance]
        if positions:
            attr=positions[0]; vb=state.GetVBuffers()[attr.vertexBuffer]
            if attr.format.compType==rd.CompType.Float and attr.format.compByteWidth==4:
                inp=rd.MeshFormat(); inp.vertexResourceId=vb.resourceId
                inp.vertexByteOffset=vb.byteOffset+attr.byteOffset+a.vertexOffset*vb.byteStride
                inp.vertexByteStride=vb.byteStride; inp.format=attr.format; inp.numIndices=a.numIndices
                inp.topology=state.GetPrimitiveTopology()
                if a.flags&rd.ActionFlags.Indexed:
                    ib=state.GetIBuffer(); inp.indexResourceId=ib.resourceId
                    inp.indexByteOffset=ib.byteOffset+a.indexOffset*ib.byteStride
                    inp.indexByteStride=ib.byteStride; inp.baseVertex=a.baseVertex
                stages.append(('vsin',inp))
        for stage,mesh in stages:
            camera=fit_camera(controller,mesh)
            cfg=rd.MeshDisplay(); cfg.type=rd.MeshDataStage.VSOut if stage=='vsout' else rd.MeshDataStage.VSIn
            cfg.cam=camera; cfg.position=mesh; cfg.position.unproject=False
            cfg.visualisationMode=rd.Visualisation.NoSolid
            pixels=[]
            for name,topology in [('wire',mesh.topology),('points',rd.Topology.PointList)]:
                cfg.position.topology=topology
                output.SetMeshDisplay(cfg); output.Display()
                rgb=bytes(output.ReadbackOutputTexture()); assert len(rgb)==320*240*3
                image=args.report.with_name(args.report.stem+f'-e{a.eventId}-{stage}-{name}.png')
                png(image,320,240,rgb); pixels.append(rgb)
                result['images'].append(str(image))
            result[stage+'_line_point_different_pixels']=sum(pixels[0][i:i+3]!=pixels[1][i:i+3] for i in range(0,len(pixels[0]),3))
            camera.Shutdown(); camera=None
        report['draws'].append(result)
        print(f'EID {a.eventId}: {len(attrs)} inputs, {len(reflection.outputSignature)} outputs, {a.numInstances} instances',flush=True)
    assert report['draws']
    for (eid,instance),digest in reversed(list(snapshots.items())):
        controller.SetFrameEvent(eid,True); mesh=controller.GetPostVSData(instance,0,rd.MeshDataStage.VSOut)
        raw=bytes(controller.GetBufferData(mesh.vertexResourceId,mesh.vertexByteOffset,mesh.vertexByteSize))
        assert hashlib.sha256(raw).hexdigest()==digest, f'Repeat mismatch {eid}/{instance}'
    report['repeat_match']=True
    output.Shutdown();output=None
    if args.save_as:
        destination=args.save_as.resolve(); assert destination!=args.capture.resolve() and not destination.exists()
        destination.parent.mkdir(parents=True,exist_ok=True)
        controller.Shutdown();controller=None
        assert file.Convert(str(destination),'rdc',None)
        file.Shutdown();file=rd.OpenCaptureFile();assert file.OpenFile(str(destination),'',None)
        status,controller=file.OpenCapture(rd.ReplayOptions(),None); assert status,str(status)
        for (eid,instance),digest in snapshots.items():
            controller.SetFrameEvent(eid,True);mesh=controller.GetPostVSData(instance,0,rd.MeshDataStage.VSOut)
            assert not mesh.status,mesh.status
            raw=bytes(controller.GetBufferData(mesh.vertexResourceId,mesh.vertexByteOffset,mesh.vertexByteSize))
            assert hashlib.sha256(raw).hexdigest()==digest, f'Save/load mismatch {eid}/{instance}'
        report['save_reload_match']=True
    report['success']=True
except Exception as error:
    report['error']=f'EID {a.eventId}: {error}'
finally:
    if output: output.Shutdown()
    if camera: camera.Shutdown()
    if controller: controller.Shutdown()
    if file: file.Shutdown()
    rd.ShutdownReplay()
    args.report.write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps({k:v for k,v in report.items() if k!='draws'},indent=2))
raise SystemExit(0 if report['success'] else 1)
