#!/usr/bin/env python3
"""Verify the production makeArgs/useArgs GPU test RDC, instruction values and optional save/reload."""
import argparse, hashlib, json, struct, sys
from pathlib import Path
from workspace import configure_environment
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('capture',type=Path);p.add_argument('--report',type=Path,required=True)
p.add_argument('--save-as',type=Path)
a=p.parse_args();build,_,_=configure_environment();sys.path.insert(0,str(build/'lib'))
import renderdoc as rd
rd.InitialiseReplay(rd.GlobalEnvironment(),[])
a.report.parent.mkdir(parents=True,exist_ok=True)
rd.SetDebugLogFile(str(a.report.resolve().with_suffix('.native.log')))
f=None;c=None;report={'capture':str(a.capture.resolve()),'build':str(build)}
def reference(gid):
 v=100+gid
 for i in range(3):v=(v*3)^i
 return v+(7 if gid%2 else 11)
def verify():
 actions=[x for x in c.GetRootActions() if x.flags & rd.ActionFlags.Dispatch]
 assert len(actions)==4
 ret=[]
 for index,action in enumerate(actions[1:3]):
  assert action.flags & rd.ActionFlags.Indirect
  assert list(action.dispatchDimension)==[3-index,2,2]
  c.SetFrameEvent(action.eventId,True);s=c.GetMetalPipelineState()
  assert s.dispatchSize==[3-index,2,2] and s.threadsPerThreadgroup==[4,1,1]
  assert s.indirectBuffer!=rd.ResourceId.Null() and s.indirectOffset==16+index*4
  output=next(b.buffer.resourceId for b in s.compute.buffers if b.slot==1)
  before=bytes(c.GetBufferData(output,0,0))
  assert list(struct.unpack('<52I',before))==[reference(i) if i<48 else 0 for i in range(52)]
  trace=c.DebugThread([1,1,1],[2,0,0])
  assert trace and trace.debugger,[m.description for m in c.GetDebugMessages()]
  assert list(trace.inputs[0].value.u32v)[:3]==[6,1,1]
  count=0;last=0;back_edge=False;result_seen=False;live={}
  states=[]
  while True:
   batch=c.ContinueDebug(trace.debugger)
   if not batch:break
   states.extend(batch)
  for state in states:
   assert state.stepIndex==count;count+=1
   back_edge|=state.nextInstruction<last;last=state.nextInstruction
   for change in state.changes:
    value=change.after;live[value.name]=value
    result_seen|=value.type==rd.VarType.UInt and value.columns==1 and value.value.u32v[0]==3850
  assert back_edge and result_seen
  for state in reversed(states[1:]):
   for change in state.changes:
    if change.before.name:live[change.after.name]=change.before
    else:live.pop(change.after.name,None)
  assert not live;c.FreeTrace(trace)
  assert bytes(c.GetBufferData(output,0,0))==before
  ret.append({'event':action.eventId,'groups':list(s.dispatchSize),'offset':s.indirectOffset,
     'steps':count,'global_id':[6,1,1],'cpu_and_gpu_result':3850,'reverse_register_changes':True,
     'replay_unchanged_sha256':hashlib.sha256(before).hexdigest()})
 return ret
try:
 f=rd.OpenCaptureFile();assert f.OpenFile(str(a.capture.resolve()),'',None)
 result,c=f.OpenCapture(rd.ReplayOptions(),None);assert result,str(result)
 report['dispatches']=verify()
 if a.save_as:
  dest=a.save_as.resolve();assert not dest.exists(),'Refusing to overwrite saved capture'
  assert f.Convert(str(dest),'rdc',None)
  c.Shutdown();c=None;f.Shutdown();f=rd.OpenCaptureFile()
  assert f.OpenFile(str(dest),'',None)
  result,c=f.OpenCapture(rd.ReplayOptions(),None);assert result,str(result)
  reloaded=verify();assert reloaded==report['dispatches']
  report['save_reload']={'path':str(dest),'bytes':dest.stat().st_size,'identical':True}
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
