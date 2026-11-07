#!/usr/bin/env python3
"""Check GPU AIR instruction traces against metal_012 texture results and restored replay state."""
import argparse, hashlib, json, re, sys, struct
from pathlib import Path
from workspace import configure_environment
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('capture',type=Path);p.add_argument('--report',type=Path,required=True)
a=p.parse_args();build,_,_=configure_environment();sys.path.insert(0,str(build/'lib'))
import renderdoc as rd
rd.InitialiseReplay(rd.GlobalEnvironment(),[])
a.report.parent.mkdir(parents=True,exist_ok=True)
rd.SetDebugLogFile(str(a.report.resolve().with_suffix('.native.log')))
f=None;c=None;report={'capture':str(a.capture.resolve()),'build':str(build),'dispatches':[]}
try:
 f=rd.OpenCaptureFile();assert f.OpenFile(str(a.capture.resolve()),'',None)
 result,c=f.OpenCapture(rd.ReplayOptions(),None);assert result,str(result)
 assert c.GetAPIProperties().shaderDebugging
 actions=[x for x in c.GetRootActions() if x.flags & rd.ActionFlags.Dispatch]
 assert len(actions)==4
 for action in actions:
  c.SetFrameEvent(action.eventId,True);s=c.GetMetalPipelineState()
  refl=c.GetPipelineState().GetShaderReflection(rd.ShaderStage.Compute)
  assert refl and refl.debugInfo.debuggable, refl.debugInfo.debugStatus if refl else 'No reflection'
  disasm=c.DisassembleShader(s.pipeline,refl,'Metal AIR')
  write=re.search(r'^\d+: .*@air.write_texture_2d[^\n]*<4 x float> (%[\w.]+)',disasm,re.M)
  assert write,'No texture write AIR register'
  target=next(t.resource for t in s.compute.textures if t.slot==1)
  desc=next(t for t in c.GetTextures() if t.resourceId==target)
  before=bytes(c.GetTextureData(target,rd.Subresource()));before_hash=hashlib.sha256(before).hexdigest()
  # Both 2D and array texture paths; nonzero workgroup and nonzero local invocation.
  x,y=(549,563) if desc.width<2048 else (1061,1075)
  group=[x//8,y//8,0];thread=[x%8,y%8,0]
  trace=c.DebugThread(group,thread)
  diagnostics=[m.description for m in c.GetDebugMessages()]
  assert trace and trace.debugger,diagnostics
  assert list(trace.inputs[0].value.u32v)[:3]==[x,y,0]
  states=[]
  while True:
   batch=c.ContinueDebug(trace.debugger)
   if not batch:break
   states.extend(batch)
   assert len(states)<65538
  assert len(states)>10
  live={};result_color=None
  for index,state in enumerate(states):
   assert state.stepIndex==index
   assert state.nextInstruction<len(trace.instInfo)
   for change in state.changes:
    live[change.after.name]=change.after
    if change.after.name==write[1]:result_color=list(change.after.value.f32v)[:4]
  assert result_color is not None,(write[1],list(live))
  encoded=[int(min(1,max(0,v))*255+0.5) for v in result_color]
  pixel=list(before[(y*desc.width+x)*4:(y*desc.width+x)*4+4])
  assert all(abs(u-v)<=1 for u,v in zip(encoded,pixel)),(encoded,pixel,result_color)
  for state in reversed(states[1:]):
   for change in state.changes:
    if not change.before.name:live.pop(change.after.name,None)
    else:live[change.after.name]=change.before
  assert not live
  c.FreeTrace(trace)
  after=bytes(c.GetTextureData(target,rd.Subresource()))
  assert hashlib.sha256(after).hexdigest()==before_hash
  report['dispatches'].append({'event':action.eventId,'group':group,'thread':thread,
    'steps':len(states),'instructions':len(disasm.splitlines()),'source_debug_information':refl.debugInfo.sourceDebugInformation,
    'color_register':write[1],'gpu_trace_color':result_color,'encoded_color':encoded,'replayed_pixel':pixel,
    'replay_unchanged_sha256':before_hash,'reverse_register_changes':'passed','diagnostics':diagnostics})
 report['status']='passed'
except BaseException as e:
 report['status']='failed';report['error']=repr(e);raise
finally:
 if c:c.Shutdown()
 if f:f.Shutdown()
 log=Path(rd.GetLogFile());native=log.read_bytes() if log.exists() else None
 rd.ShutdownReplay()
 if native:a.report.with_suffix('.native.log').write_bytes(native)
 a.report.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
 print(json.dumps(report,ensure_ascii=False,indent=2))
