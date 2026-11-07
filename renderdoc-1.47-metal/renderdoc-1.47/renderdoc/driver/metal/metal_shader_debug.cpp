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

MetalDebugProgram *MetalReplay::GetDebugProgram(ResourceId shader)
{
  auto found = m_DebugPrograms.find(shader);
  if(found != m_DebugPrograms.end())
    return found->second;
  auto object = Find(shader);
  if(!object || object->m_Type != eResFunction)
    return NULL;
  auto function = (WrappedMTLFunction *)object;
  auto parent = Find(function->libraryId);
  if(!parent || parent->m_Type != eResLibrary)
    return NULL;
  auto library = (WrappedMTLLibrary *)parent;
  auto program = MetalPrepareDebugShader(library->capturedBinary, library->capturedSource,
                                         Unwrap(function)->name()->utf8String(), shader);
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
  auto function = library->newFunction(
      NS::String::string(state.compute.entryPoint.c_str(), NS::UTF8StringEncoding));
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
  ShaderDebugTrace *ret = NULL;
  if(!completed || data[1] || !data[0] || data[0] > capacity)
    DebugError(eventId, !completed ? gpuError
                        : data[1]  ? "GPU instruction trace exceeded 65536 steps"
                                   : "Selected invocation produced no trace");
  else
  {
    auto debugger = new MetalTraceDebugger;
    ret = new ShaderDebugTrace;
    ret->stage = ShaderStage::Compute;
    ret->debugger = debugger;
    for(uint32_t i = 0; i < program->instructions.size(); i++)
    {
      InstructionSourceInfo info;
      info.instruction = i;
      info.lineInfo.disassemblyLine = i + 1;
      ret->instInfo.push_back(info);
    }
    ShaderVariable input;
    input.name = "thread_position_in_grid";
    input.type = VarType::UInt;
    input.rows = 1;
    input.columns = 3;
    for(int i = 0; i < 3; i++)
      input.value.u32v[i] = data[2 + i];
    ret->inputs.push_back(input);
    ShaderDebugState initial;
    initial.nextInstruction = data[8];
    initial.callstack = {state.compute.entryPoint};
    debugger->states.push_back(initial);
    std::map<rdcstr, ShaderVariable> variables;
    for(uint32_t i = 0; i < data[0]; i++)
    {
      uint32_t *record = data + 8 + i * stride, id = record[0];
      if(id >= program->instructions.size())
      {
        DebugError(eventId, "Invalid GPU trace instruction index");
        delete debugger;
        delete ret;
        ret = NULL;
        break;
      }
      const auto &instruction = program->instructions[id];
      ShaderDebugState step;
      step.stepIndex = i + 1;
      step.nextInstruction = i + 1 < data[0] ? data[8 + (i + 1) * stride] : id;
      step.callstack = {state.compute.entryPoint};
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
  }
  traceBuffer->release();
  queue->release();
  pipeline->release();
  return ret ? ret : emptyTrace();
}
