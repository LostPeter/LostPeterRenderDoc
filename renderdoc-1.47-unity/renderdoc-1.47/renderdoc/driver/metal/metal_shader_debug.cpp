/******************************************************************************
 * The MIT License (MIT)
 *
 * Copyright (c) 2022-2026 Baldur Karlsson
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 ******************************************************************************/

#include <dispatch/dispatch.h>
#include "metal_buffer.h"
#include "metal_debug.h"
#include "metal_device.h"
#include "metal_function.h"
#include "metal_library.h"
#include "metal_replay.h"
#include "metal_state.h"
#include "metal_texture.h"
#include "metal_render_pipeline_state.h"

MetalDebugProgram *MetalReplay::GetDebugProgram(ResourceId shader)
{
  auto found = m_DebugPrograms.find(shader);
  if(found != m_DebugPrograms.end())
    return found->second;
  auto object = Find(shader);
  if(!object || object->m_Type != eResFunction)
    return NULL;
  auto function = (WrappedMTLFunction *)object;
  auto type=Unwrap(function)->functionType();
  ShaderStage stage=type==MTL::FunctionTypeVertex ? ShaderStage::Vertex : type==MTL::FunctionTypeFragment ? ShaderStage::Pixel : ShaderStage::Compute;
  auto parent = Find(function->libraryId);
  if(!parent || parent->m_Type != eResLibrary)
    return NULL;
  auto library = (WrappedMTLLibrary *)parent;
  auto symbols=m_ShaderSymbols.find(shader);
  bool supplied=symbols!=m_ShaderSymbols.end() && !symbols->second.binary.empty();
  auto program = MetalPrepareDebugShader(supplied ? symbols->second.binary:library->capturedBinary,
                                         supplied ? rdcstr():library->capturedSource,
                                         Unwrap(function)->name()->utf8String(), shader, stage);
  if(symbols!=m_ShaderSymbols.end())
  {
    program->reflection.debugInfo.compileFlags.flags.push_back({"RenderDoc Metal Debug Symbols","#pragma enable_metal_debug_symbols"});
    if(!symbols->second.error.empty())
    {program->reflection.debugInfo.debuggable=false;program->reflection.debugInfo.debugStatus="MSL symbols: "+symbols->second.error;program->error=program->reflection.debugInfo.debugStatus;}
  }
  m_DebugPrograms[shader] = program;
  return program;
}
void MetalReplay::DebugError(uint32_t event, const rdcstr &message)
{
  RDCERR("Metal shader debug at EID %u: %s", event, message.c_str());
  DebugMessage msg;
  msg.eventId = event;
  msg.category = MessageCategory::Execution;
  msg.severity = MessageSeverity::High;
  msg.source = MessageSource::RuntimeWarning;
  msg.description = "Metal shader debug: " + message;
  m_DebugMessages.push_back(msg);
}
ShaderDebugTrace *MetalReplay::DebugThread(uint32_t eventId,
                                           const rdcfixedarray<uint32_t, 3> &groupid,
                                           const rdcfixedarray<uint32_t, 3> &threadid)
{
  auto emptyTrace = []() {
    auto trace = new ShaderDebugTrace;
    trace->stage = ShaderStage::Compute;
    return trace;
  };
  ScopedMetalAutoreleasePool pool;
  ReplayLog(eventId, eReplay_Full);
  auto state = GetMetalPipelineState();
  if(!state.valid || !state.computeActive)
  {
    DebugError(eventId, "Select a compute dispatch");
    return emptyTrace();
  }
  for(int i = 0; i < 3; i++)
  {
    uint64_t threads = state.threadsPerThreadgroup[i], count = state.dispatchSize[i];
    uint64_t global = uint64_t(groupid[i]) * threads + threadid[i];
    if(global > UINT32_MAX || !threads || threadid[i] >= threads ||
       (state.dispatchUsesThreads ? global >= count : groupid[i] >= count))
    {
      DebugError(eventId, "Group or thread is outside this dispatch");
      return emptyTrace();
    }
  }
  auto program = GetDebugProgram(state.compute.function);
  if(!program || !program->reflection.debugInfo.debuggable || !MetalCompileDebugShader(*program))
  {
    DebugError(eventId, program ? program->error : "Shader AIR is unavailable");
    return emptyTrace();
  }
  NS::Error *error = NULL;
  auto device = Unwrap(m_pDriver);
  auto binary = dispatch_data_create(program->library.data(), program->library.size(), NULL,
                                     DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  auto library = device->newLibrary(binary, &error);
  dispatch_release(binary);
  if(!library)
  {
    DebugError(eventId,
               error ? error->localizedDescription()->utf8String() : "Cannot load trace library");
    return emptyTrace();
  }
  auto selected=(WrappedMTLFunction *)Find(state.compute.function);
  MTL::Function *function=NULL;
  auto name=NS::String::string(state.compute.entryPoint.c_str(),NS::UTF8StringEncoding);
  if(selected && selected->specialised)
  {auto constants=MetalMakeFunctionConstants(selected->constants);function=library->newFunction(name,constants,&error);constants->release();}
  else function=library->newFunction(name);
  auto pipeline = function ? device->newComputePipelineState(function, &error) : NULL;
  if(function)
    function->release();
  library->release();
  if(!pipeline)
  {
    DebugError(eventId, error ? error->localizedDescription()->utf8String()
                              : "Cannot create trace pipeline");
    return emptyTrace();
  }
  const uint32_t capacity = 65536, stride = 17;
  auto traceBuffer =
      device->newBuffer((8 + capacity * stride) * sizeof(uint32_t), MTL::ResourceStorageModeShared);
  auto queue = device->newCommandQueue();
  if(!traceBuffer || !queue)
  {
    if(traceBuffer)
      traceBuffer->release();
    if(queue)
      queue->release();
    pipeline->release();
    DebugError(eventId, "Cannot allocate GPU trace resources");
    return emptyTrace();
  }
  memset(traceBuffer->contents(), 0, traceBuffer->length());
  auto data = (uint32_t *)traceBuffer->contents();
  for(int i = 0; i < 3; i++)
    data[2 + i] = groupid[i] * state.threadsPerThreadgroup[i] + threadid[i];
  ReplayLog(eventId, eReplay_WithoutDraw);
  auto commands = queue->commandBuffer();
  auto encoder = commands->computeCommandEncoder();
  encoder->setComputePipelineState(pipeline);
  for(const auto &binding : state.compute.buffers)
  {
    if(!binding.inlineData.empty())
      encoder->setBytes(binding.inlineData.data(), binding.inlineData.size(), binding.slot);
    else
    {
      auto object = Find(binding.buffer.resourceId);
      if(object)
        encoder->setBuffer(Unwrap((WrappedMTLBuffer *)object), binding.buffer.byteOffset,
                           binding.slot);
    }
  }
  for(const auto &binding : state.compute.textures)
  {
    auto object = Find(binding.resource);
    if(object)
      encoder->setTexture(Unwrap((WrappedMTLTexture *)object), binding.slot);
  }
  for(const auto &binding : state.compute.samplers)
  {
    auto object = Find(binding.descriptor.object);
    if(object)
      encoder->setSamplerState(Unwrap((WrappedMTLSamplerState *)object), binding.descriptor.minLOD,
                               binding.descriptor.maxLOD, binding.slot);
  }
  for(size_t i = 0; i < state.threadgroupMemory.size(); i++)
    if(state.threadgroupMemory[i])
      encoder->setThreadgroupMemoryLength(state.threadgroupMemory[i], i);
  encoder->setBuffer(traceBuffer, 0, program->traceSlot);
  auto size = MTL::Size(state.dispatchSize[0], state.dispatchSize[1], state.dispatchSize[2]);
  auto threads = MTL::Size(state.threadsPerThreadgroup[0], state.threadsPerThreadgroup[1],
                           state.threadsPerThreadgroup[2]);
  if(state.dispatchUsesThreads)
    encoder->dispatchThreads(size, threads);
  else
    encoder->dispatchThreadgroups(size, threads);
  encoder->endEncoding();
  commands->commit();
  commands->waitUntilCompleted();
  bool completed = commands->status() == MTL::CommandBufferStatusCompleted;
  rdcstr gpuError = commands->error() ? commands->error()->localizedDescription()->utf8String()
                                      : "GPU trace dispatch failed";
  // Tracing can write resources and atomics. Restore original outputs even on failure/overflow.
  ReplayLog(eventId, eReplay_Full);
  ShaderDebugTrace *ret=NULL;
  if(!completed) DebugError(eventId,gpuError);
  else ret=ReadShaderTrace(eventId,*program,data,ShaderStage::Compute,"thread_position_in_grid");
  traceBuffer->release();
  queue->release();
  pipeline->release();
  return ret ? ret : emptyTrace();
}

ShaderDebugTrace *MetalReplay::ReadShaderTrace(uint32_t eventId, MetalDebugProgram &program,
                                                uint32_t *data,ShaderStage stage,const rdcstr &inputName)
{
  const uint32_t capacity=65536,stride=17;
  auto empty=[&]() {auto trace=new ShaderDebugTrace;trace->stage=stage;return trace;};
  if(data[1] || !data[0] || data[0]>capacity)
  {DebugError(eventId,data[1] ? "GPU instruction trace exceeded 65536 steps":"Selected invocation produced no trace (coverage, depth test, discard or unsupported draw)");return empty();}
    auto debugger = new MetalTraceDebugger;
    auto ret = new ShaderDebugTrace;
    ret->stage = stage;
    ret->debugger = debugger;
    for(uint32_t i = 0; i < program.instructions.size(); i++)
    {
      InstructionSourceInfo info;
      info.instruction = i;
      info.lineInfo=program.instructions[i].location;
      info.lineInfo.disassemblyLine = i + 1;
      ret->instInfo.push_back(info);
    }
    ShaderVariable input;
    input.name = inputName;
    input.type = VarType::UInt;
    input.rows = 1;
    input.columns = 3;
    for(int i = 0; i < 3; i++)
      input.value.u32v[i] = data[2 + i];
    ret->inputs.push_back(input);
    ShaderDebugState initial;
    initial.nextInstruction = data[8];
    initial.callstack = {program.reflection.entryPoint};
    debugger->states.push_back(initial);
    std::map<rdcstr, ShaderVariable> variables;
    for(uint32_t i = 0; i < data[0]; i++)
    {
      uint32_t *record = data + 8 + i * stride, id = record[0];
      if(id >= program.instructions.size())
      {
        DebugError(eventId, "Invalid GPU trace instruction index");
        delete debugger;
        delete ret;
        ret = NULL;
        break;
      }
      const auto &instruction = program.instructions[id];
      ShaderDebugState step;
      step.stepIndex = i + 1;
      step.nextInstruction = i + 1 < data[0] ? data[8 + (i + 1) * stride] : id;
      step.callstack = {program.reflection.entryPoint};
      if(instruction.columns)
      {
        ShaderVariable value;
        value.name = instruction.name;
        value.rows = 1;
        value.columns = instruction.columns;
        value.type = instruction.floating ? (instruction.bits == 16   ? VarType::Half
                                             : instruction.bits == 32 ? VarType::Float
                                                                      : VarType::Double)
                                          : (instruction.bits == 64   ? VarType::ULong
                                             : instruction.bits == 16 ? VarType::UShort
                                             : instruction.bits == 8  ? VarType::UByte
                                             : instruction.bits == 1  ? VarType::Bool
                                                                      : VarType::UInt);
        for(uint32_t c = 0; c < instruction.columns; c++)
        {
          if(instruction.bits == 64)
            memcpy(&value.value.u64v[c], record + 1 + c * 2, 8);
          else if(instruction.bits == 16)
            value.value.u16v[c] = (uint16_t)record[1 + c];
          else if(instruction.bits == 8)
            value.value.u8v[c] = (uint8_t)record[1 + c];
          else
            value.value.u32v[c] = record[1 + c];
        }
        ShaderVariableChange change;
        auto before = variables.find(value.name);
        if(before != variables.end())
          change.before = before->second;
        change.after = value;
        step.changes.push_back(change);
        variables[value.name] = value;
      }
      debugger->states.push_back(step);
    }
  return ret ? ret:empty();
}

ShaderDebugTrace *MetalReplay::DebugGraphics(uint32_t eventId, ShaderStage stage,
                                            uint32_t x,uint32_t y,uint32_t z,uint32_t primitive)
{
  auto empty=[&]() {auto t=new ShaderDebugTrace;t->stage=stage;return t;};
  ScopedMetalAutoreleasePool pool;
  ReplayLog(eventId,eReplay_Full);
  auto state=GetMetalPipelineState();
  if(!state.valid || state.computeActive || !state.count || !state.instances)
  {DebugError(eventId,"Select a non-empty draw call");return empty();}
  if((stage==ShaderStage::Vertex && (y<state.baseInstance || y-state.baseInstance>=state.instances)) ||
     (stage==ShaderStage::Pixel && (z>=state.sampleCount || int64_t(x)>=int64_t(state.rasterizer.scissor.width)+state.rasterizer.scissor.x || int64_t(y)>=int64_t(state.rasterizer.scissor.height)+state.rasterizer.scissor.y)))
  {DebugError(eventId,"Invocation is outside this draw");return empty();}
  auto shader=stage==ShaderStage::Vertex ? state.vertex.function:state.fragment.function;
  auto program=GetDebugProgram(shader);
  if(!program || !program->reflection.debugInfo.debuggable || !MetalCompileDebugShader(*program))
  {DebugError(eventId,program ? program->error:"Shader AIR unavailable");return empty();}
  auto original=m_pDriver->m_ReplayPipelineObject;
  if(!original || original->descriptor.maxVertexAmplificationCount>1)
  {DebugError(eventId,"Vertex amplification tracing is not supported");return empty();}
  // Avoid overwriting a vertex fetch slot even if it is absent from AIR resource metadata.
  if(stage==ShaderStage::Vertex) for(const auto &a:original->descriptor.vertexDescriptor.attributes)
    if(a.format!=MTL::VertexFormatInvalid && a.bufferIndex==program->traceSlot)
    {DebugError(eventId,"Trace buffer overlaps a vertex input layout slot");return empty();}
  auto fn=(WrappedMTLFunction *)Find(shader); auto device=Unwrap(m_pDriver);NS::Error *error=NULL;
  auto binary=dispatch_data_create(program->library.data(),program->library.size(),NULL,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  auto library=device->newLibrary(binary,&error);dispatch_release(binary);
  if(!library) {DebugError(eventId,error ? error->localizedDescription()->utf8String():"Trace library failed");return empty();}
  MTL::Function *function=NULL;
  if(fn->specialised) {auto constants=MetalMakeFunctionConstants(fn->constants);function=library->newFunction(Unwrap(fn)->name(),constants,&error);constants->release();}
  else function=library->newFunction(Unwrap(fn)->name());
  library->release();
  if(!function) {DebugError(eventId,error ? error->localizedDescription()->utf8String():"Trace function failed");return empty();}
  auto desc=(MTL::RenderPipelineDescriptor *)original->descriptor;
  if(stage==ShaderStage::Vertex) desc->setVertexFunction(function); else desc->setFragmentFunction(function);
  // Added trace writes invalidate original per-buffer immutable declarations.
  auto bindings=stage==ShaderStage::Vertex ? desc->vertexBuffers():desc->fragmentBuffers();
  bindings->object(program->traceSlot)->setMutability(MTL::MutabilityMutable);
  auto pipeline=device->newRenderPipelineState(desc,&error);desc->release();function->release();
  if(!pipeline) {DebugError(eventId,error ? error->localizedDescription()->utf8String():"Trace render pipeline failed");return empty();}
  auto buffer=device->newBuffer((8+65536*17)*sizeof(uint32_t),MTL::ResourceStorageModeShared);
  if(!buffer) {pipeline->release();DebugError(eventId,"GPU trace allocation failed");return empty();}
  memset(buffer->contents(),0,buffer->length());auto data=(uint32_t *)buffer->contents();
  data[2]=x;data[3]=y;data[4]=z;data[5]=primitive;
  m_pDriver->m_ShaderTracePipeline=pipeline;m_pDriver->m_ShaderTraceBuffer=buffer;
  m_pDriver->m_ShaderTraceSlot=program->traceSlot;m_pDriver->m_ShaderTraceStage=stage;m_pDriver->m_ShaderTraceEvent=eventId;
  // Replay the original draw with every lane active (derivatives/SIMD) and claim just one trace.
  ReplayLog(eventId,eReplay_Full);
  m_pDriver->m_ShaderTracePipeline=NULL;m_pDriver->m_ShaderTraceBuffer=NULL;m_pDriver->m_ShaderTraceEvent=0;
  auto result=ReadShaderTrace(eventId,*program,data,stage,stage==ShaderStage::Vertex ? "vertex_id / instance_id":"pixel / sample");
  // Restore original buffers/atomics/attachments before returning to analysis or another debug.
  ReplayLog(eventId,eReplay_Full);
  buffer->release();pipeline->release();return result;
}
