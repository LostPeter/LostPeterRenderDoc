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

#include "metal_buffer.h"
#include "metal_command_buffer.h"
#include "metal_command_queue.h"
#include "metal_compute.h"
#include "metal_device.h"
#include "metal_function.h"
#include "metal_library.h"
#include "metal_replay.h"
#include "metal_texture.h"
#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"

TEST_CASE("Metal GPU generated indirect dispatch and instruction debugging",
          "[metal][gpu][.integration]")
{
  ScopedMetalAutoreleasePool pool;
  auto real = MTL::CreateSystemDefaultDevice();
  REQUIRE(real != NULL);
  auto capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  auto device = (MTL::Device *)capture;
  NS::Error *error = NULL;
  auto source = NS::String::string(R"(
#include <metal_stdlib>
using namespace metal;
kernel void makeArgs(device uint *args [[buffer(0)]],uint gid [[thread_position_in_grid]])
{ if(gid==0) {args[0]=3;args[1]=2;args[2]=2;} }
kernel void useArgs(device uint *args [[buffer(0)]],device uint *output [[buffer(1)]],
    constant uint &iterations [[buffer(2)]],threadgroup uint *scratch [[threadgroup(0)]],
    uint3 pos [[thread_position_in_grid]],uint3 local [[thread_position_in_threadgroup]])
{
  uint tid=local.x;
  uint gid=pos.x+12*(pos.y+2*pos.z);
  uint v=100+gid;
  for(uint i=0;i<iterations;i++) v=(v*3)^i;
  scratch[tid]=v;threadgroup_barrier(mem_flags::mem_threadgroup);
  output[gid]=scratch[tid]+(gid%2?7:11);
  if(gid==0) args[0]=0;
})",
                                   NS::UTF8StringEncoding);
  auto lib = device->newLibrary(source, NULL, &error);
  INFO((error ? error->localizedDescription()->utf8String() : "MSL source compiled"));
  REQUIRE(lib != NULL);
  auto gen = lib->newFunction(NS::String::string("makeArgs", NS::UTF8StringEncoding));
  REQUIRE(gen != NULL);
  auto use = lib->newFunction(NS::String::string("useArgs", NS::UTF8StringEncoding));
  REQUIRE(use != NULL);
  auto genPSO = device->newComputePipelineState(gen, &error);
  REQUIRE(genPSO != NULL);
  auto usePSO = device->newComputePipelineState(use, &error);
  REQUIRE(usePSO != NULL);
  auto gpuArgs = device->newBuffer(64, MTL::ResourceStorageModePrivate);
  REQUIRE(gpuArgs != NULL);
  uint32_t args[8] = {0, 0, 0, 0, 0, 2, 2, 2}, zeros[52] = {};
  auto cpuArgs = device->newBuffer(args, sizeof(args), MTL::ResourceStorageModeShared);
  auto output = device->newBuffer(zeros, sizeof(zeros), MTL::ResourceStorageModeShared);
  auto queue = device->newCommandQueue();
  REQUIRE(queue != NULL);
  rdcstr prefix = FileIO::GetTempFolderFilename() + "/metal-indirect-debug";
  const char *testCapture = getenv("RENDERDOC_METAL_TEST_CAPTURE");
  if(testCapture)
    prefix = rdcstr(testCapture) + "-indirect-debug";
  RenderDoc::Inst().SetCaptureFileTemplate(prefix);
  size_t before = RenderDoc::Inst().GetCaptures().size();
  capture->StartFrameCapture(DeviceOwnedWindow(capture, NULL));
  auto commands = queue->commandBuffer();
  auto enc = commands->computeCommandEncoder();
  enc->setComputePipelineState(genPSO);
  enc->setBuffer(gpuArgs, 16, 0);
  enc->dispatchThreadgroups(MTL::Size(1, 1, 1), MTL::Size(1, 1, 1));
  enc->memoryBarrier(MTL::BarrierScopeBuffers);
  enc->setComputePipelineState(usePSO);
  enc->setBuffer(output, 0, 1);
  uint32_t iterations = 3;
  enc->setBytes(&iterations, 4, 2);
  enc->setThreadgroupMemoryLength(16, 0);
  enc->dispatchThreadgroups(gpuArgs, 16, MTL::Size(4, 1, 1));
  enc->memoryBarrier(MTL::BarrierScopeBuffers);
  enc->dispatchThreadgroups(cpuArgs, 20, MTL::Size(4, 1, 1));
  iterations = 20000;
  enc->setBytes(&iterations, 4, 2);
  enc->dispatchThreadgroups(MTL::Size(1, 1, 1), MTL::Size(4, 1, 1));
  enc->endEncoding();
  commands->commit();
  commands->waitUntilCompleted();
  REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
  auto desc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 1, 1, false);
  desc->setStorageMode(MTL::StorageModeShared);
  auto present = device->newTexture(desc);
  REQUIRE(present != NULL);
  uint32_t pixel = 0xff112233;
  present->replaceRegion(MTL::Region(0, 0, 1, 1), 0, &pixel, 4);
  capture->SetLastPresentedIamge(GetResID(GetWrapped(present)));
  REQUIRE(capture->EndFrameCapture(DeviceOwnedWindow(capture, NULL)));
  auto captures = RenderDoc::Inst().GetCaptures();
  REQUIRE(captures.size() == before + 1);
  RDCLOG("Metal indirect/debug capture: %s", captures.back().path.c_str());
  auto file = RENDERDOC_OpenCaptureFile();
  REQUIRE(file->OpenFile(captures.back().path, "", NULL).OK());
  auto opened = file->OpenCapture(ReplayOptions(), NULL);
  INFO(opened.first.Message().c_str());
  REQUIRE(opened.first.OK());
  auto controller = opened.second;
  rdcarray<ActionDescription> actions;
  for(const auto &action : controller->GetRootActions())
    if(action.flags & ActionFlags::Dispatch)
      actions.push_back(action);
  REQUIRE(actions.size() == 4);
  auto reference = [](uint32_t gid) {
    uint32_t v = 100 + gid;
    for(uint32_t i = 0; i < 3; i++)
      v = (v * 3) ^ i;
    return v + (gid % 2 ? 7 : 11);
  };
  for(uint32_t index = 1; index < 3; index++)
    for(uint32_t cycle = 0; cycle < 2; cycle++)
    {
      REQUIRE(bool(actions[index].flags & ActionFlags::Indirect));
      REQUIRE(actions[index].dispatchDimension[0] == (index == 1 ? 3 : 2));
      controller->SetFrameEvent(actions[index].eventId, true);
      auto state = controller->GetMetalPipelineState();
      REQUIRE(state.indirectBuffer != ResourceId());
      REQUIRE(state.indirectOffset == (index == 1 ? 16 : 20));
      REQUIRE(state.dispatchSize[0] == (index == 1 ? 3 : 2));
      REQUIRE(state.threadsPerThreadgroup[0] == 4);
      auto bytes = controller->GetBufferData(state.compute.buffers[1].buffer.resourceId, 0, 0);
      REQUIRE(bytes.size() == sizeof(zeros));
      for(uint32_t i = 0; i < 52; i++)
      {
        uint32_t v;
        memcpy(&v, bytes.data() + 4 * i, 4);
        REQUIRE(v == (i < 48 ? reference(i) : 0));
      }
      auto reflection = controller->GetShader(ResourceId(), state.compute.function,
                                              {"useArgs", ShaderStage::Compute});
      REQUIRE(reflection != NULL);
      INFO(reflection->debugInfo.debugStatus.c_str());
      REQUIRE(reflection->debugInfo.debuggable);
      REQUIRE(controller->GetPipelineState().GetShaderReflection(ShaderStage::Compute) != NULL);
      auto disasm = controller->DisassembleShader(state.pipeline, reflection, "Metal AIR");
      REQUIRE(disasm.contains("phi"));
      auto trace = controller->DebugThread({1, 1, 1}, {2, 0, 0});
      for(const auto &msg : controller->GetDebugMessages())
        INFO(msg.description.c_str());
      REQUIRE(trace != NULL);
      REQUIRE(trace->debugger != NULL);
      REQUIRE(trace->inputs[0].value.u32v[0] == 6);
      REQUIRE(trace->inputs[0].value.u32v[1] == 1);
      REQUIRE(trace->inputs[0].value.u32v[2] == 1);
      rdcarray<ShaderDebugState> states;
      for(;;)
      {
        auto batch = controller->ContinueDebug(trace->debugger);
        if(batch.empty())
          break;
        states.append(batch);
      }
      REQUIRE(states.size() > 20);
      bool sawResult = false, sawBackEdge = false;
      std::map<rdcstr, ShaderVariable> live;
      for(size_t i = 1; i < states.size(); i++)
      {
        REQUIRE(states[i].stepIndex == i);
        if(states[i].nextInstruction < states[i - 1].nextInstruction)
          sawBackEdge = true;
        for(const auto &change : states[i].changes)
        {
          if(change.after.type == VarType::UInt && change.after.columns == 1 &&
             change.after.value.u32v[0] == reference(42))
            sawResult = true;
          live[change.after.name] = change.after;
        }
      }
      REQUIRE(sawBackEdge);
      REQUIRE(sawResult);
      // Reverse all mutable register changes, just as the UI's backward step does.
      for(size_t i = states.size() - 1; i > 0; i--)
        for(const auto &change : states[i].changes)
        {
          if(change.before.name.empty())
            live.erase(change.after.name);
          else
            live[change.after.name] = change.before;
        }
      REQUIRE(live.empty());
      controller->FreeTrace(trace);
      REQUIRE(controller->GetBufferData(state.compute.buffers[1].buffer.resourceId, 0, 0) == bytes);
      auto invalid = controller->DebugThread({100, 0, 0}, {0, 0, 0});
      REQUIRE(invalid != NULL);
      REQUIRE(invalid->debugger == NULL);
      controller->FreeTrace(invalid);
    }
  controller->SetFrameEvent(actions[3].eventId, true);
  auto finalState = controller->GetMetalPipelineState();
  auto outputId = finalState.compute.buffers[1].buffer.resourceId;
  auto beforeOverflow = controller->GetBufferData(outputId, 0, 0);
  auto overflow = controller->DebugThread({0, 0, 0}, {1, 0, 0});
  REQUIRE(overflow != NULL);
  REQUIRE(overflow->debugger == NULL);
  auto diagnostics = controller->GetDebugMessages();
  bool reportedOverflow = false;
  for(const auto &msg : diagnostics)
    if(msg.description.contains("65536"))
      reportedOverflow = true;
  REQUIRE(reportedOverflow);
  controller->FreeTrace(overflow);
  REQUIRE(controller->GetBufferData(outputId, 0, 0) == beforeOverflow);
  controller->Shutdown();
  file->Shutdown();
}
#endif
