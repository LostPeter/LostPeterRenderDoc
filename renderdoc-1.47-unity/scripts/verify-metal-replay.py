#!/usr/bin/env python3
"""Verify native Metal draw replay, bindings, repeatability and export the final draw target."""
import argparse, hashlib, json, sys
from pathlib import Path
from workspace import configure_environment
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('capture',type=Path);p.add_argument('--report',type=Path,required=True)
a=p.parse_args();build,_,_=configure_environment();sys.path.insert(0,str(build/'lib'))
import renderdoc as rd
rd.InitialiseReplay(rd.GlobalEnvironment(),[])
rd.SetDebugLogFile(str(a.report.resolve().with_suffix('.native.log')))
f=rd.OpenCaptureFile();controller=None;report={};failed=False
try:
    status=f.OpenFile(str(a.capture.resolve()),'',None);assert status,str(status)
    status,controller=f.OpenCapture(rd.ReplayOptions(),None);assert status,str(status)
    assert controller.GetAPIProperties().pipelineType==rd.GraphicsAPI.Metal
    actions=[]
    def walk(items):
        for item in items:
            actions.append(item);walk(item.children)
    walk(controller.GetRootActions())
    report['actions']=[{'eid':x.eventId,'name':x.GetName(controller.GetStructuredFile()),'flags':str(x.flags),'indices':x.numIndices,'outputs':[str(t) for t in x.outputs if t!=rd.ResourceId.Null()]} for x in actions]
    draws=[x for x in actions if x.flags & rd.ActionFlags.Drawcall]
    assert draws,'No draws captured'
    report['draws']=[]
    for draw in draws:
        controller.SetFrameEvent(draw.eventId,True)
        state=controller.GetPipelineState()
        assert state.IsCaptureLoaded()
        outputs=state.GetOutputTargets();assert outputs,'Missing output bindings'
        target=outputs[0].resource
        assert target!=rd.ResourceId.Null()
        data=bytes(controller.GetTextureData(target,rd.Subresource()))
        assert data,'Empty texture readback'
        metal=controller.GetMetalPipelineState()
        assert metal.valid and metal.eventId==draw.eventId
        assert metal.count==draw.numIndices and metal.instances==draw.numInstances
        assert metal.vertex.function!=rd.ResourceId.Null() and metal.vertex.entryPoint
        assert metal.fragment.function!=rd.ResourceId.Null() and metal.fragment.entryPoint
        assert metal.rasterizer.viewport.width>0 and metal.rasterizer.scissor.width>0
        assert any(attachment.resource==target for attachment in metal.attachments)
        if draw.flags & rd.ActionFlags.Indexed:
            assert metal.indexed and metal.indexBuffer.resourceId!=rd.ResourceId.Null()
        else:
            assert not metal.indexed and metal.indexBuffer.resourceId==rd.ResourceId.Null()
        stage_state={'eid':metal.eventId,'vertex':metal.vertex.entryPoint,'fragment':metal.fragment.entryPoint,
                     'viewport':[metal.rasterizer.viewport.x,metal.rasterizer.viewport.y,metal.rasterizer.viewport.width,metal.rasterizer.viewport.height],
                     'scissor':[metal.rasterizer.scissor.x,metal.rasterizer.scissor.y,metal.rasterizer.scissor.width,metal.rasterizer.scissor.height],
                     'depth_compare':metal.depthStencil.depthCompare.name,'depth_write':metal.depthStencil.depthWrite,
                     'vertex_buffers':[{'slot':binding.slot,'id':str(binding.buffer.resourceId),'offset':binding.buffer.byteOffset,'inline_bytes':len(binding.inlineData)} for binding in metal.vertex.buffers],
                     'attachments':[{'name':attachment.name,'id':str(attachment.resource),'load':attachment.loadAction,'store':attachment.storeAction} for attachment in metal.attachments]}
        report.setdefault('metal_pipeline',[]).append(stage_state)
        report['draws'].append({'eid':draw.eventId,'target':str(target),'sha256':hashlib.sha256(data).hexdigest(),'bytes':len(data),'sampled_colors':len(set(data[i:i+4] for i in range(0,len(data),max(4,(len(data)//4096)//4*4)))),'native_state':controller.GetNativePipelineState()})
    last=draws[-1];controller.SetFrameEvent(last.eventId,True)
    target=controller.GetPipelineState().GetOutputTargets()[0].resource
    first=hashlib.sha256(bytes(controller.GetTextureData(target,rd.Subresource()))).hexdigest()
    controller.SetFrameEvent(draws[0].eventId,True);controller.SetFrameEvent(last.eventId,True)
    repeat=hashlib.sha256(bytes(controller.GetTextureData(target,rd.Subresource()))).hexdigest()
    assert first==repeat,'Repeated replay changed the image'
    report['repeat_match']=True
    controller.SetFrameEvent(1,True)
    assert not controller.GetMetalPipelineState().valid,'Stale pipeline before the first render pass'
    controller.SetFrameEvent(last.eventId,True)
    save=rd.TextureSave();save.resourceId=target;save.destType=rd.FileType.PNG
    png=a.report.resolve().with_suffix('.png')
    result=controller.SaveTexture(save,str(png));assert result,str(result)
    report['image']=str(png);report['success']=True
except Exception as error:
    report['error']=str(error);failed=True
finally:
    if controller:controller.Shutdown()
    f.Shutdown()
    log=Path(rd.GetLogFile());native=log.read_bytes() if log.is_file() else None
    rd.ShutdownReplay()
    if native:a.report.with_suffix('.native.log').write_bytes(native)
    a.report.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps(report,ensure_ascii=False,indent=2))
raise SystemExit(1 if failed else 0)
