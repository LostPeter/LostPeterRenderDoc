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

#include "metal_compute.h"
#include "metal_device.h"
#include "metal_command_queue.h"
#include "metal_command_buffer.h"
#include "metal_buffer.h"
#include "metal_texture.h"
#include "metal_library.h"
#include "metal_function.h"
#include "metal_replay.h"

#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"

TEST_CASE("Metal compute dispatch RDC restores buffers textures and pipeline state", "[metal][gpu][.integration]")
{
  ScopedMetalAutoreleasePool pool;
  auto real = MTL::CreateSystemDefaultDevice(); REQUIRE(real != NULL);
  auto capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  auto device = (MTL::Device *)capture;
  NS::Error *error = NULL;
  auto source = NS::String::string(R"(
#include <metal_stdlib>
using namespace metal;
kernel void csFill(device uint *output [[buffer(0)]], constant uint &value [[buffer(1)]],
    texture2d<float, access::write> image [[texture(0)]], threadgroup uint *scratch [[threadgroup(0)]],
    uint2 gid [[thread_position_in_grid]], uint2 local [[thread_position_in_threadgroup]])
{
  uint lane = local.y * 4 + local.x;
  scratch[lane] = value;
  threadgroup_barrier(mem_flags::mem_threadgroup);
  if(gid.x >= image.get_width() || gid.y >= image.get_height()) return;
  output[gid.y * image.get_width() + gid.x] = scratch[lane] + gid.x + gid.y * image.get_width();
  image.write(float4(float(scratch[lane])/255.0, float(gid.x)/255.0, float(gid.y)/255.0, 1), gid);
})", NS::UTF8StringEncoding);
  auto library = device->newLibrary(source, NULL, &error); REQUIRE(library != NULL);
  auto function = library->newFunction(NS::String::string("csFill", NS::UTF8StringEncoding)); REQUIRE(function != NULL);
  auto pipeline = device->newComputePipelineState(function, &error); REQUIRE(pipeline != NULL);
  auto pipelineDesc = MTL::ComputePipelineDescriptor::alloc()->init();
  pipelineDesc->setComputeFunction(function);
  pipelineDesc->setLabel(NS::String::string("Compute Second", NS::UTF8StringEncoding));
  auto secondPipeline = device->newComputePipelineState(pipelineDesc, MTL::PipelineOptionNone, NULL, &error);
  pipelineDesc->release(); REQUIRE(secondPipeline != NULL);
  REQUIRE(pipeline->threadExecutionWidth() > 0);
  uint32_t initial[68] = {}; uint32_t firstValue = 17;
  auto buffer = device->newBuffer(initial, sizeof(initial), MTL::ResourceStorageModeShared);
  auto constants = device->newBuffer(&firstValue, sizeof(firstValue), MTL::ResourceStorageModeShared);
  auto desc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 8, 8, false);
  desc->setStorageMode(MTL::StorageModeShared); desc->setUsage((MTL::TextureUsage)(MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite));
  auto target = device->newTexture(desc); REQUIRE(target != NULL);
  byte zero[256] = {}; target->replaceRegion(MTL::Region(0,0,8,8), 0, zero, 32);
  auto queue = device->newCommandQueue(); REQUIRE(queue != NULL);
  rdcstr prefix = FileIO::GetTempFolderFilename() + "/metal-compute-internal";
  const char *testCapture = getenv("RENDERDOC_METAL_TEST_CAPTURE");
  if(testCapture) prefix = rdcstr(testCapture) + "-compute";
  RenderDoc::Inst().SetCaptureFileTemplate(prefix);
  size_t before = RenderDoc::Inst().GetCaptures().size();
  capture->StartFrameCapture(DeviceOwnedWindow(capture, NULL));
  auto commands = queue->commandBuffer(); auto encoder = commands->computeCommandEncoder(); REQUIRE(encoder != NULL);
  encoder->setComputePipelineState(pipeline);
  encoder->setBuffer(buffer, 0, 0); encoder->setBuffer(constants, 0, 1); encoder->setTexture(target, 0);
  encoder->setThreadgroupMemoryLength(64, 0);
  encoder->dispatchThreadgroups(MTL::Size(2,2,1), MTL::Size(4,4,1));
  encoder->memoryBarrier((MTL::BarrierScope)(MTL::BarrierScopeBuffers | MTL::BarrierScopeTextures));
  encoder->endEncoding();
  auto pass = MTL::ComputePassDescriptor::alloc()->init(); pass->setDispatchType(MTL::DispatchTypeSerial);
  encoder = commands->computeCommandEncoder(pass); pass->release(); REQUIRE(encoder != NULL);
  encoder->setComputePipelineState(secondPipeline);
  encoder->setBuffer(buffer, 0, 0); encoder->setBufferOffset(16, 0);
  encoder->setBuffer(constants, 0, 1);
  uint32_t secondValue = 61; encoder->setBytes(&secondValue, sizeof(secondValue), 1);
  encoder->setTexture(target, 0); encoder->setThreadgroupMemoryLength(64, 0);
  encoder->dispatchThreads(MTL::Size(7,5,1), MTL::Size(4,4,1)); encoder->endEncoding();
  // Exercise dispatch-type creation independently, with no GPU work.
  encoder = commands->computeCommandEncoder(MTL::DispatchTypeSerial); REQUIRE(encoder != NULL); encoder->endEncoding();
  commands->commit(); commands->waitUntilCompleted();
  REQUIRE((uint32_t)commands->status() == (uint32_t)MTL::CommandBufferStatusCompleted);
  capture->SetLastPresentedIamge(GetResID(GetWrapped(target)));
  REQUIRE(capture->EndFrameCapture(DeviceOwnedWindow(capture, NULL)));
  auto captures = RenderDoc::Inst().GetCaptures(); REQUIRE(captures.size() == before + 1);
  RDCLOG("Metal compute capture: %s", captures.back().path.c_str());
  auto file = RENDERDOC_OpenCaptureFile(); REQUIRE(file->OpenFile(captures.back().path, "", NULL).OK());
  auto opened = file->OpenCapture(ReplayOptions(), NULL); INFO(opened.first.Message().c_str()); REQUIRE(opened.first.OK());
  auto controller = opened.second; REQUIRE(controller != NULL);
  rdcarray<ActionDescription> dispatches;
  for(const auto &action : controller->GetRootActions()) if(action.flags & ActionFlags::Dispatch) dispatches.push_back(action);
  REQUIRE(dispatches.size() == 2);
  for(uint32_t cycle = 0; cycle < 3; cycle++) for(uint32_t draw = 0; draw < 2; draw++)
  {
    controller->SetFrameEvent(dispatches[draw].eventId, true);
    auto state = controller->GetMetalPipelineState(); REQUIRE(state.valid); REQUIRE(state.computeActive);
    REQUIRE(state.compute.entryPoint == "csFill"); REQUIRE(state.compute.buffers.size() == 2);
    REQUIRE(state.compute.textures.size() == 1); REQUIRE(state.threadgroupMemory[0] == 64);
    REQUIRE(state.threadsPerThreadgroup[0] == 4); REQUIRE(state.threadExecutionWidth > 0);
    REQUIRE(state.dispatchUsesThreads == (draw == 1));
    REQUIRE(state.dispatchSize[0] == (draw == 0 ? 2 : 7));
    REQUIRE(controller->GetPipelineState().GetComputePipelineObject() == state.pipeline);
    REQUIRE(controller->GetPipelineState().GetShader(ShaderStage::Compute) == state.compute.function);
    if(draw == 1)
    { REQUIRE(state.label == "Compute Second"); REQUIRE(state.compute.buffers[0].buffer.byteOffset == 16);
      REQUIRE(state.compute.buffers[1].inlineData.size() == 4); }
    auto image = controller->GetTextureData(state.compute.textures[0].resource, Subresource()); REQUIRE(image.size() == 256);
    for(uint32_t y=0;y<8;y++) for(uint32_t x=0;x<8;x++)
    {
      const byte *pixel = image.data() + (y*8+x)*4;
      REQUIRE(pixel[0] == (draw == 1 && x < 7 && y < 5 ? 61 : 17));
      REQUIRE(pixel[1] == x); REQUIRE(pixel[2] == y); REQUIRE(pixel[3] == 255);
    }
    bytebuf bytes = controller->GetBufferData(state.compute.buffers[0].buffer.resourceId, 0, 0);
    REQUIRE(bytes.size() == sizeof(initial));
    for(uint32_t i=0;i<68;i++)
    {
      uint32_t value; memcpy(&value, bytes.data()+i*4, 4);
      bool second = draw == 1 && i >= 4 && (i-4)/8 < 5 && (i-4)%8 < 7;
      REQUIRE(value == (second ? 61 + i - 4 : (i < 64 ? 17 + i : 0)));
    }
  }
  controller->SetFrameEvent(dispatches[1].eventId,true);
  auto trace=controller->DebugThread({1,1,0},{2,0,0}); REQUIRE(trace!=NULL);
  for(const auto &msg:controller->GetDebugMessages()) INFO(msg.description.c_str());
  REQUIRE(trace->debugger!=NULL);
  bool sawInteger=false,sawColor=false;
  for(;;)
  {
    auto states=controller->ContinueDebug(trace->debugger);if(states.empty())break;
    for(const auto &state:states) for(const auto &change:state.changes)
    {
      auto &value=change.after;
      if(value.type==VarType::UInt && value.columns==1 && value.value.u32v[0]==99) sawInteger=true;
      if(value.type==VarType::Float && value.columns==4 && fabsf(value.value.f32v[0]-61.0f/255.0f)<0.00001f &&
         fabsf(value.value.f32v[1]-6.0f/255.0f)<0.00001f && fabsf(value.value.f32v[2]-4.0f/255.0f)<0.00001f) sawColor=true;
    }
  }
  REQUIRE(sawInteger); REQUIRE(sawColor);controller->FreeTrace(trace);
  controller->SetFrameEvent(1, true); REQUIRE_FALSE(controller->GetMetalPipelineState().valid);
  controller->Shutdown(); file->Shutdown();
}
#endif
