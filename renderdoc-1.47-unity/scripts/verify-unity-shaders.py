#!/usr/bin/env python3
"""Verify actual Unity Metal shader viewing, GPU instruction traces and frame restoration."""
import argparse, hashlib, json, struct, sys
from pathlib import Path
from workspace import configure_environment
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('capture',type=Path)
parser.add_argument('--report',type=Path,required=True)
parser.add_argument('--events',type=int,nargs='+',default=[3625,4742,6994,8204])
parser.add_argument('--save-as',type=Path)
args=parser.parse_args()
build,_,_=configure_environment();sys.path.insert(0,str(build/'lib'))
import renderdoc as rd
rd.InitialiseReplay(rd.GlobalEnvironment(),[])
f=c=None
report={'capture':str(args.capture.resolve()),'build':str(build),'shaders':[],'traces':[],'success':False}
def digest(data): return hashlib.sha256(bytes(data)).hexdigest()
def walk(actions):
    for a in actions:
        yield a
        yield from walk(a.children)
def run_capture(path):
    global f,c
    f=rd.OpenCaptureFile();assert f.OpenFile(str(path),'',None)
    status,c=f.OpenCapture(rd.ReplayOptions(),None);assert status,str(status)
    return {a.eventId:a for a in walk(c.GetRootActions())}
def trace_steps(trace):
    assert trace and trace.debugger
    steps=[];changes=0
    while True:
        batch=c.ContinueDebug(trace.debugger)
        if not batch:break
        for step in batch:
            steps.append((step.stepIndex,step.nextInstruction))
            changes+=len(step.changes)
    assert len(steps)>2 and changes>0
    return {'steps':len(steps),'register_changes':changes,'path_hash':digest(repr(steps).encode()),
            'source_mapped_instructions':sum(i.lineInfo.fileIndex>=0 for i in trace.instInfo)}
expected={}
try:
    actions=run_capture(args.capture.resolve())
    unique=set()
    for eid in args.events:
        a=actions[eid];c.SetFrameEvent(eid,True);pipe=c.GetPipelineState();metal=c.GetMetalPipelineState()
        print('Inspect',eid,flush=True)
        targets=[t for t in metal.attachments if t.resource!=rd.ResourceId.Null()]
        before={str(t.resource):digest(c.GetTextureData(t.resource,rd.Subresource(t.mip,t.slice,0))) for t in targets}
        for stage in [rd.ShaderStage.Vertex,rd.ShaderStage.Pixel]:
            refl=pipe.GetShaderReflection(stage);assert refl,f'No {stage} reflection'
            asm=c.DisassembleShader(metal.pipeline,refl,'Metal AIR');assert asm,f'No {stage} AIR'
            key=(str(refl.resourceId),str(stage))
            if key not in unique:
                report['shaders'].append({'event':eid,'stage':str(stage),'entry':refl.entryPoint,
                    'air_bytes':len(asm),'source_files':[s.filename for s in refl.debugInfo.files],
                    'source_mapping':refl.debugInfo.sourceDebugInformation,
                    'debuggable':refl.debugInfo.debuggable,'status':refl.debugInfo.debugStatus})
                unique.add(key)
            assert refl.debugInfo.debuggable,refl.debugInfo.debugStatus
            # Fullscreen Bloom/composition draws provide a covered fragment at the target centre.
            if stage==rd.ShaderStage.Pixel and eid not in [6994,8204]:continue
            if stage==rd.ShaderStage.Vertex:
                idx=0
                if metal.indexed:
                    width=metal.indexBuffer.byteStride
                    raw=c.GetBufferData(metal.indexBuffer.resourceId,metal.indexBuffer.byteOffset,width)
                    idx=struct.unpack('<H' if width==2 else '<I',bytes(raw))[0]+metal.baseVertex
                trace=c.DebugVertex(0,0,idx,0)
            else:
                color=next(t for t in targets if t.name.startswith('Color'))
                tex=next(t for t in c.GetTextures() if t.resourceId==color.resource);inputs=rd.DebugPixelInputs()
                trace=c.DebugPixel(max(0,(tex.width>>color.mip)//2),max(0,(tex.height>>color.mip)//2),inputs)
            result={'event':eid,'stage':str(stage)}
            try:result.update(trace_steps(trace))
            finally:
                if trace:c.FreeTrace(trace)
            report['traces'].append(result)
            after={str(t.resource):digest(c.GetTextureData(t.resource,rd.Subresource(t.mip,t.slice,0))) for t in targets}
            assert before==after,'Debug changed frame attachments'
            expected[(eid,str(stage))]=result['path_hash']
            print(result,flush=True)
    # Revisit backwards and check trace paths (and save/reload when requested).
    if args.save_as:
        destination=args.save_as.resolve();assert not destination.exists() and destination!=args.capture.resolve()
        destination.parent.mkdir(parents=True,exist_ok=True)
        c.Shutdown();c=None;assert f.Convert(str(destination),'rdc',None);f.Shutdown();f=None
        actions=run_capture(destination)
    for (eid,stage),path_hash in reversed(list(expected.items())):
        c.SetFrameEvent(eid,True);m=c.GetMetalPipelineState()
        if stage==str(rd.ShaderStage.Vertex):
            idx=0
            if m.indexed:
                width=m.indexBuffer.byteStride;raw=c.GetBufferData(m.indexBuffer.resourceId,m.indexBuffer.byteOffset,width)
                idx=struct.unpack('<H' if width==2 else '<I',bytes(raw))[0]+m.baseVertex
            trace=c.DebugVertex(0,0,idx,0)
        else:
            color=next(t for t in m.attachments if t.name.startswith('Color') and t.resource!=rd.ResourceId.Null())
            tex=next(t for t in c.GetTextures() if t.resourceId==color.resource);trace=c.DebugPixel((tex.width>>color.mip)//2,(tex.height>>color.mip)//2,rd.DebugPixelInputs())
        try:assert trace_steps(trace)['path_hash']==path_hash,f'Repeat trace changed at {eid}'
        finally:
            if trace:c.FreeTrace(trace)
    report['repeat_match']=True;report['save_reload_match']=bool(args.save_as);report['success']=True
except Exception as e:
    report['error']=str(e)
    if c:report['debug_messages']=[m.description for m in c.GetDebugMessages()]
finally:
    if c:c.Shutdown()
    if f:f.Shutdown()
    rd.ShutdownReplay()
    args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
raise SystemExit(0 if report['success'] else 1)
