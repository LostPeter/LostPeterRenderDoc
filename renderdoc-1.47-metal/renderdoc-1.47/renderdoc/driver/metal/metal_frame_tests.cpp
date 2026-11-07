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

#include "metal_device.h"
#include "metal_texture.h"
#include "metal_command_queue.h"
#include "metal_command_buffer.h"
#include "metal_render_command_encoder.h"
#include "metal_render_pipeline_state.h"
#include "metal_buffer.h"
#include "metal_function.h"
#include "metal_library.h"
#include "metal_replay.h"

#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"
#include <iostream>

TEST_CASE("Metal texture mip and array initial contents round trip", "[metal][gpu][.integration]")
{
  std::cout.setf(std::ios::unitbuf);
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *real = MTL::CreateSystemDefaultDevice();
  REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  real->retain();
  WrappedMTLDevice *replay = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());
  MTL::TextureDescriptor *desc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 17, 9, true);
  desc->setMipmapLevelCount(3); desc->setArrayLength(2); desc->setTextureType(MTL::TextureType2DArray);
  desc->setStorageMode(MTL::StorageModeShared);
  WrappedMTLTexture *texture = GetWrapped(((MTL::Device *)capture)->newTexture(desc));
  REQUIRE(texture != NULL);
  for(uint32_t layer = 0; layer < 2; layer++)
    for(uint32_t mip = 0; mip < 3; mip++)
    {
      uint32_t width = RDCMAX(1U, 17U >> mip), height = RDCMAX(1U, 9U >> mip);
      uint64_t pitch = width * 4 + 12;
      bytebuf bytes; bytes.resize(pitch * height);
      memset(bytes.data(), 0xcc, bytes.size());
      for(uint32_t y = 0; y < height; y++)
        for(uint32_t x = 0; x < width; x++)
        {
          byte *p = bytes.data() + y * pitch + x * 4;
          p[0] = byte(20 + layer * 50); p[1] = byte(40 + mip * 30); p[2] = byte(x + y); p[3] = 255;
        }
      ((MTL::Texture *)texture)->replaceRegion(MTL::Region(0, 0, 0, width, height, 1), mip, layer,
                                               bytes.data(), pitch, pitch * height);
    }
  REQUIRE(capture->Prepare_InitialState(texture));
  MetalInitialContents initial = capture->GetResourceManager()->GetInitialContents(GetResID(texture));
  REQUIRE(initial.textureSubresources.size() == 6);
  // Rebuild a Private GPU texture from the captured Shared texture's initial state.
  desc->setStorageMode(MTL::StorageModePrivate);
  WrappedMTLTexture *destination = GetWrapped(((MTL::Device *)replay)->newTexture(desc));
  REQUIRE(destination != NULL);
  StreamWriter bytes(1024);
  {
    WriteSerialiser ser(&bytes, Ownership::Nothing);
    SCOPED_SERIALISE_CHUNK(SystemChunk::InitialContents);
    REQUIRE(capture->Serialise_InitialState(ser, GetResID(destination), NULL, &initial));
  }
  {
    ReadSerialiser ser(new StreamReader(bytes.GetData(), bytes.GetOffset()), Ownership::Stream);
    ser.SetUserData(replay->GetResourceManager());
    ser.SetVersion(MetalInitParams::CurrentVersion);
    REQUIRE(ser.ReadChunk<SystemChunk>() == SystemChunk::InitialContents);
    REQUIRE(replay->Serialise_InitialState(ser, ResourceId(), NULL, NULL));
    ser.EndChunk(); REQUIRE_FALSE(ser.IsErrored());
  }
  MetalInitialContents loaded = replay->GetResourceManager()->GetInitialContents(GetResID(destination));
  for(int pass = 0; pass < 2; pass++)
  {
    replay->Apply_InitialState(destination, loaded);
    MetalInitialContents result;
    MTL::CommandQueue *queue = real->newCommandQueue();
    REQUIRE(ReadMetalTexture(real, queue, Unwrap(destination), result));
    queue->release();
    REQUIRE(result.textureSubresources.size() == loaded.textureSubresources.size());
    for(const MetalTextureSubresource &part : result.textureSubresources)
      for(uint32_t y = 0; y < part.height; y++)
        for(uint32_t x = 0; x < part.width; x++)
        {
          const byte *p = result.resourceContents.data() + part.offset + y * part.rowPitch + x * 4;
          REQUIRE(p[0] == byte(20 + part.slice * 50));
          REQUIRE(p[1] == byte(40 + part.mip * 30));
          REQUIRE(p[2] == byte(x + y)); REQUIRE(p[3] == 255);
        }
  }
  Unwrap(destination)->release(); Unwrap(texture)->release();
  pool->release();
}

TEST_CASE("Metal depth stencil planes restore and bridge ownership survives releases", "[metal][gpu][.integration]")
{
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *real = MTL::CreateSystemDefaultDevice(); REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  MTL::Device *device = (MTL::Device *)capture;
  for(int i = 0; i < 128; i++)
  {
    MTL::Buffer *buffer = device->newBuffer(256, MTL::ResourceStorageModeShared);
    ResourceId id = GetResID(GetWrapped(buffer));
    buffer->retain(); buffer->release();
    REQUIRE(capture->GetResourceManager()->HasResource(id));
    buffer->release();
    REQUIRE_FALSE(capture->GetResourceManager()->HasResource(id));
  }
  MTL::TextureDescriptor *desc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatDepth32Float_Stencil8, 19, 11, false);
  desc->setStorageMode(MTL::StorageModePrivate); desc->setUsage(MTL::TextureUsageRenderTarget);
  MTL::Texture *texture = real->newTexture(desc), *destination = real->newTexture(desc);
  REQUIRE(texture != NULL); REQUIRE(destination != NULL);
  MTL::CommandQueue *queue = real->newCommandQueue();
  MTL::CommandBuffer *commands = queue->commandBuffer();
  MTL::RenderPassDescriptor *pass = MTL::RenderPassDescriptor::renderPassDescriptor();
  pass->depthAttachment()->setTexture(texture); pass->depthAttachment()->setClearDepth(0.375);
  pass->depthAttachment()->setLoadAction(MTL::LoadActionClear); pass->depthAttachment()->setStoreAction(MTL::StoreActionStore);
  pass->stencilAttachment()->setTexture(texture); pass->stencilAttachment()->setClearStencil(0x37);
  pass->stencilAttachment()->setLoadAction(MTL::LoadActionClear); pass->stencilAttachment()->setStoreAction(MTL::StoreActionStore);
  commands->renderCommandEncoder(pass)->endEncoding(); commands->commit(); commands->waitUntilCompleted();
  REQUIRE((uint32_t)commands->status() == (uint32_t)MTL::CommandBufferStatusCompleted);
  MetalInitialContents initial;
  REQUIRE(ReadMetalTexture(real, queue, texture, initial)); REQUIRE(initial.textureSubresources.size() == 2);
  StreamWriter bytes(1024);
  { WriteSerialiser ser(&bytes, Ownership::Nothing); ser.SetVersion(MetalInitParams::CurrentVersion);
    SCOPED_SERIALISE_CHUNK(SystemChunk::InitialContents);
    ser.Serialise("texture"_lit, initial.textureSubresources); ser.Serialise("contents"_lit, initial.resourceContents); }
  MetalInitialContents loaded; loaded.type = eResTexture;
  { ReadSerialiser ser(new StreamReader(bytes.GetData(), bytes.GetOffset()), Ownership::Stream);
    ser.SetVersion(MetalInitParams::CurrentVersion); REQUIRE(ser.ReadChunk<SystemChunk>() == SystemChunk::InitialContents);
    ser.Serialise("texture"_lit, loaded.textureSubresources); ser.Serialise("contents"_lit, loaded.resourceContents); ser.EndChunk(); REQUIRE_FALSE(ser.IsErrored()); }
  for(int repeat = 0; repeat < 2; repeat++)
  {
    REQUIRE(ApplyMetalTexture(real, queue, destination, loaded));
    MetalInitialContents result; REQUIRE(ReadMetalTexture(real, queue, destination, result));
    for(const MetalTextureSubresource &part : result.textureSubresources)
      for(uint32_t y = 0; y < part.height; y++) for(uint32_t x = 0; x < part.width; x++)
      {
        const byte *pixel = result.resourceContents.data() + part.offset + y * part.rowPitch + x * (part.plane == 1 ? 4 : 1);
        if(part.plane == 1) { float depth; memcpy(&depth, pixel, 4); REQUIRE(depth == 0.375f); }
        else REQUIRE(*pixel == 0x37);
      }
  }
  queue->release(); destination->release(); texture->release(); pool->release();
}

TEST_CASE("Metal indexed textured draw captures to RDC and replays on GPU", "[metal][gpu][.integration]")
{
  std::cout.setf(std::ios::unitbuf);
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *real = MTL::CreateSystemDefaultDevice();
  REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  MTL::Device *device = (MTL::Device *)capture;
  NS::Error *error = NULL;
  NS::String *source = NS::String::string(R"(
#include <metal_stdlib>
using namespace metal;
struct Out { float4 position [[position]]; float2 uv; };
vertex Out vsMain(uint id [[vertex_id]]) {
  const float2 positions[4] = {float2(-1,-1), float2(1,-1), float2(1,1), float2(-1,1)};
  Out o; o.position = float4(positions[id], 0.5, 1); o.uv = positions[id]*0.5+0.5; return o;
}
fragment float4 fsMain(Out in [[stage_in]], texture2d<float> tex [[texture(0)]], sampler samp [[sampler(0)]]) {
  return tex.sample(samp, in.uv);
}
)", NS::UTF8StringEncoding);
  MTL::Library *library = device->newLibrary(source, NULL, &error);
  INFO((error ? error->localizedDescription()->utf8String() : "compiled"));
  REQUIRE(library != NULL);
  MTL::Function *vs = library->newFunction(NS::String::string("vsMain", NS::UTF8StringEncoding));
  MTL::Function *fs = library->newFunction(NS::String::string("fsMain", NS::UTF8StringEncoding));
  MTL::RenderPipelineDescriptor *pipelineDesc = MTL::RenderPipelineDescriptor::alloc()->init();
  pipelineDesc->setVertexFunction(vs); pipelineDesc->setFragmentFunction(fs);
  pipelineDesc->colorAttachments()->object(0)->setPixelFormat(MTL::PixelFormatRGBA8Unorm);
  pipelineDesc->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);
  auto colorAttachment = pipelineDesc->colorAttachments()->object(0);
  colorAttachment->setBlendingEnabled(true);
  colorAttachment->setSourceRGBBlendFactor(MTL::BlendFactorSourceAlpha);
  colorAttachment->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
  colorAttachment->setSourceAlphaBlendFactor(MTL::BlendFactorOne);
  colorAttachment->setDestinationAlphaBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
  MTL::RenderPipelineState *pipeline = device->newRenderPipelineState(pipelineDesc, &error);
  REQUIRE(pipeline != NULL);
  pipelineDesc->release();
  MTL::SamplerDescriptor *samplerDesc = MTL::SamplerDescriptor::alloc()->init();
  samplerDesc->setMinFilter(MTL::SamplerMinMagFilterNearest);
  samplerDesc->setMagFilter(MTL::SamplerMinMagFilterNearest);
  MTL::SamplerState *sampler = device->newSamplerState(samplerDesc);
  REQUIRE(sampler != NULL); samplerDesc->release();
  MTL::DepthStencilDescriptor *depthDesc = MTL::DepthStencilDescriptor::alloc()->init();
  depthDesc->setDepthCompareFunction(MTL::CompareFunctionLess);
  depthDesc->setDepthWriteEnabled(true);
  MTL::DepthStencilState *depthState = device->newDepthStencilState(depthDesc);
  REQUIRE(depthState != NULL); depthDesc->release();
  MTL::TextureDescriptor *textureDesc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 8, 8, false);
  textureDesc->setStorageMode(MTL::StorageModeShared);
  MTL::Texture *input = device->newTexture(textureDesc);
  REQUIRE(input != NULL);
  byte pixels[8 * 8 * 4];
  for(size_t i = 0; i < sizeof(pixels); i += 4)
  { pixels[i] = 16; pixels[i+1] = 64; pixels[i+2] = 128; pixels[i+3] = 128; }
  input->replaceRegion(MTL::Region(0, 0, 8, 8), 0, pixels, 8 * 4);
  textureDesc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 64, 64, false);
  textureDesc->setStorageMode(MTL::StorageModePrivate);
  textureDesc->setUsage((MTL::TextureUsage)(MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead));
  MTL::Texture *target = device->newTexture(textureDesc);
  REQUIRE(target != NULL);
  textureDesc->setPixelFormat(MTL::PixelFormatDepth32Float);
  MTL::Texture *depth = device->newTexture(textureDesc);
  REQUIRE(depth != NULL);
  uint16_t indices[] = {0, 1, 2, 0, 2, 3};
  MTL::Buffer *indexBuffer = device->newBuffer(indices, sizeof(indices), MTL::ResourceStorageModeShared);
  MTL::CommandQueue *queue = device->newCommandQueue();
  REQUIRE(queue != NULL);
  rdcstr prefix = FileIO::GetTempFolderFilename() + "/metal-internal-offscreen";
  const char *testCapture = getenv("RENDERDOC_METAL_TEST_CAPTURE");
  if(testCapture) prefix = testCapture;
  RenderDoc::Inst().SetCaptureFileTemplate(prefix);
  size_t before = RenderDoc::Inst().GetCaptures().size();
  capture->StartFrameCapture(DeviceOwnedWindow(capture, NULL));
  MTL::CommandBuffer *commands = queue->commandBuffer();
  MTL::RenderPassDescriptor *pass = MTL::RenderPassDescriptor::renderPassDescriptor();
  pass->colorAttachments()->object(0)->setTexture(target);
  pass->colorAttachments()->object(0)->setLoadAction(MTL::LoadActionClear);
  pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionStore);
  pass->colorAttachments()->object(0)->setClearColor(MTL::ClearColor(0,0,0,1));
  pass->depthAttachment()->setTexture(depth);
  pass->depthAttachment()->setLoadAction(MTL::LoadActionClear);
  pass->depthAttachment()->setStoreAction(MTL::StoreActionStore);
  pass->depthAttachment()->setClearDepth(1);
  MTL::RenderCommandEncoder *encoder = commands->renderCommandEncoder(pass);
  encoder->setRenderPipelineState(pipeline);
  encoder->setViewport(MTL::Viewport{0,0,64,64,0,1});
  encoder->setScissorRect(MTL::ScissorRect{0,0,64,64});
  encoder->setDepthStencilState(depthState);
  encoder->setFragmentTexture(input, 0);
  encoder->setFragmentSamplerState(sampler, 0);
  encoder->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, 6, MTL::IndexTypeUInt16, indexBuffer, 0, 1, 0, 0);
  encoder->endEncoding(); commands->commit(); commands->waitUntilCompleted();
  capture->SetLastPresentedIamge(GetResID(GetWrapped(target)));
  REQUIRE(capture->EndFrameCapture(DeviceOwnedWindow(capture, NULL)));
  rdcarray<CaptureData> captures = RenderDoc::Inst().GetCaptures();
  REQUIRE(captures.size() == before + 1);
  rdcstr path = captures.back().path;
  INFO(path.c_str());
  RDCLOG("Metal offscreen capture: %s", path.c_str());
  ICaptureFile *file = RENDERDOC_OpenCaptureFile();
  ResultDetails result = file->OpenFile(path, "", NULL);
  REQUIRE(result.OK());
  IReplayController *controller = NULL;
  auto opened = file->OpenCapture(ReplayOptions(), NULL);
  result = opened.first;
  controller = opened.second;
  INFO(result.Message().c_str()); REQUIRE(result.OK());
  REQUIRE(controller != NULL);
  REQUIRE(controller->GetAPIProperties().pipelineType == GraphicsAPI::Metal);
  const rdcarray<ActionDescription> &actions = controller->GetRootActions();
  REQUIRE(actions.size() >= 2);
  REQUIRE(actions[0].flags & ActionFlags::Drawcall);
  REQUIRE(actions[0].flags & ActionFlags::Indexed);
  ResourceId output = actions[0].outputs[0];
  REQUIRE(output != ResourceId());
  controller->SetFrameEvent(actions[0].eventId, true);
  const PipeState &state = controller->GetPipelineState();
  REQUIRE(state.IsCaptureLoaded()); REQUIRE(state.GetOutputTargets().size() == 1);
  REQUIRE(state.GetOutputTargets()[0].resource == output);
  REQUIRE(state.GetIBuffer().resourceId != ResourceId());
  REQUIRE(state.GetReadOnlyResources(ShaderStage::Pixel).size() == 1);
  MetalPipe::State metal = controller->GetMetalPipelineState();
  REQUIRE(metal.valid); REQUIRE(metal.eventId == actions[0].eventId);
  REQUIRE(metal.count == 6); REQUIRE(metal.indexed);
  REQUIRE(metal.vertex.entryPoint == "vsMain"); REQUIRE(metal.fragment.entryPoint == "fsMain");
  REQUIRE(metal.rasterizer.viewport.width == 64.0f); REQUIRE(metal.rasterizer.scissor.width == 64);
  REQUIRE(metal.depthStencil.depthCompare == CompareFunction::Less); REQUIRE(metal.depthStencil.depthWrite);
  REQUIRE(metal.fragment.textures.size() == 1); REQUIRE(metal.fragment.samplers.size() == 1);
  REQUIRE(metal.blends[0].sourceRGB == "MTLBlendFactorSourceAlpha");
  controller->SetFrameEvent(1, true); REQUIRE_FALSE(controller->GetMetalPipelineState().valid);
  controller->SetFrameEvent(actions[0].eventId, true);
  bytebuf data = controller->GetTextureData(output, Subresource());
  REQUIRE(data.size() == 64 * 64 * 4);
  for(size_t y = 1; y < 63; y++)
    for(size_t x = 1; x < 63; x++)
    {
      const byte *p = data.data() + (y * 64 + x) * 4;
      REQUIRE(p[0] == 8); REQUIRE(p[1] == 32); REQUIRE(p[2] == 64); REQUIRE(p[3] == 255);
    }
  controller->Shutdown(); file->Shutdown();
  pool->release();
}
#endif
