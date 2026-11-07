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
#include "maths/formatpacking.h"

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
  uint32_t samples = GENERATE(1U, 2U);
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
  pipelineDesc->setRasterSampleCount(samples);
  auto colorAttachment = pipelineDesc->colorAttachments()->object(0);
  colorAttachment->setBlendingEnabled(true);
  colorAttachment->setSourceRGBBlendFactor(MTL::BlendFactorSourceAlpha);
  colorAttachment->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
  colorAttachment->setSourceAlphaBlendFactor(MTL::BlendFactorOne);
  colorAttachment->setDestinationAlphaBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
  MTL::RenderPipelineReflection *reflection = NULL;
  MTL::RenderPipelineState *pipeline = device->newRenderPipelineState(pipelineDesc, MTL::PipelineOptionArgumentInfo, &reflection, &error);
  REQUIRE(reflection != NULL);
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
  textureDesc->setUsage((MTL::TextureUsage)(MTL::TextureUsageShaderRead | MTL::TextureUsagePixelFormatView));
  MTL::Texture *input = device->newTexture(textureDesc);
  REQUIRE(input != NULL);
  byte pixels[8 * 8 * 4];
  for(size_t i = 0; i < sizeof(pixels); i += 4)
  { pixels[i] = 16; pixels[i+1] = 64; pixels[i+2] = 128; pixels[i+3] = 128; }
  input->replaceRegion(MTL::Region(0, 0, 8, 8), 0, pixels, 8 * 4);
  MTL::Texture *view1 = input->newTextureView(MTL::PixelFormatRGBA8Unorm); REQUIRE(view1 != NULL);
  REQUIRE(view1->parentTexture() == input);
  MTL::Texture *view2 = view1->newTextureView(MTL::PixelFormatRGBA8Unorm, MTL::TextureType2D, NS::Range(0, 1), NS::Range(0, 1)); REQUIRE(view2 != NULL);
  MTL::TextureSwizzleChannels channels = {MTL::TextureSwizzleRed, MTL::TextureSwizzleGreen, MTL::TextureSwizzleBlue, MTL::TextureSwizzleAlpha};
  MTL::Texture *view3 = view2->newTextureView(MTL::PixelFormatRGBA8Unorm, MTL::TextureType2D, NS::Range(0, 1), NS::Range(0, 1), channels); REQUIRE(view3 != NULL);
  // Release caller ownership of every parent before capture. The view owns its storage.
  input->release(); view1->release(); view2->release(); input = view3;
  textureDesc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 64, 64, false);
  textureDesc->setSampleCount(samples);
  if(samples > 1) textureDesc->setTextureType(MTL::TextureType2DMultisample);
  textureDesc->setStorageMode(samples > 1 ? MTL::StorageModeMemoryless : MTL::StorageModePrivate);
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
  REQUIRE(capture->SetCaptureOutputTexture(GetWrapped(samples > 1 ? input : target)));
  capture->StartFrameCapture(DeviceOwnedWindow(capture, NULL));
  MTL::CommandBufferDescriptor *commandDesc = MTL::CommandBufferDescriptor::alloc()->init();
  commandDesc->setRetainedReferences(false);
  commandDesc->setErrorOptions(MTL::CommandBufferErrorOptionEncoderExecutionStatus);
  MTL::CommandBuffer *commands = queue->commandBuffer(commandDesc);
  commandDesc->release();
  REQUIRE_FALSE(commands->retainedReferences());
  commands->pushDebugGroup(NS::String::string("Unity command buffer", NS::UTF8StringEncoding));
  MTL::RenderPassDescriptor *pass = MTL::RenderPassDescriptor::renderPassDescriptor();
  pass->colorAttachments()->object(0)->setTexture(target);
  pass->colorAttachments()->object(0)->setLoadAction(MTL::LoadActionClear);
  pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionUnknown);
  pass->colorAttachments()->object(0)->setClearColor(MTL::ClearColor(0,0,0,1));
  pass->depthAttachment()->setTexture(depth);
  pass->depthAttachment()->setLoadAction(MTL::LoadActionClear);
  pass->depthAttachment()->setStoreAction(MTL::StoreActionUnknown);
  pass->depthAttachment()->setClearDepth(1);
  MTL::RenderCommandEncoder *encoder = commands->renderCommandEncoder(pass);
  encoder->pushDebugGroup(NS::String::string("Unity render pass", NS::UTF8StringEncoding));
  encoder->insertDebugSignpost(NS::String::string("Textured draw", NS::UTF8StringEncoding));
  encoder->setColorStoreActionOptions(MTL::StoreActionOptionNone, 0);
  encoder->setDepthStoreActionOptions(MTL::StoreActionOptionNone);
  encoder->setRenderPipelineState(pipeline);
  encoder->setViewport(MTL::Viewport{0,0,64,64,0,1});
  encoder->setScissorRect(MTL::ScissorRect{0,0,64,64});
  encoder->setDepthStencilState(depthState);
  encoder->setFragmentTexture(input, 0);
  encoder->setFragmentSamplerState(sampler, 0);
  encoder->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, 6, MTL::IndexTypeUInt16, indexBuffer, 0, 1, 0, 0);
  if(samples > 1)
  {
    encoder->setDepthStencilState(NULL); // allow the equal-depth second draw to blend
    encoder->setScissorRect(MTL::ScissorRect{0,0,32,64});
    encoder->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, 6, MTL::IndexTypeUInt16, indexBuffer, 0, 1, 0, 0);
  }
  // Select captured stores after draws. Replay must retain memoryless/discarded attachments.
  encoder->setColorStoreAction(samples > 1 ? MTL::StoreActionDontCare : MTL::StoreActionStore, 0);
  encoder->setDepthStoreAction(samples > 1 ? MTL::StoreActionDontCare : MTL::StoreActionStore);
  encoder->popDebugGroup(); encoder->endEncoding(); commands->popDebugGroup();
  commands->commit(); commands->waitUntilCompleted();
  REQUIRE(IsActiveCapturing(capture->GetState())); // app-controlled capture remains explicit
  capture->SetLastPresentedIamge(GetResID(GetWrapped(input)));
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
  REQUIRE(actions.back().copyDestination == GetResID(GetWrapped(samples > 1 ? input : target)));
  REQUIRE(actions[0].flags & ActionFlags::PushMarker);
  REQUIRE(actions[0].customName == "Unity command buffer");
  REQUIRE(actions[0].children.size() >= 2);
  REQUIRE(actions[0].children[0].customName == "Unity render pass");
  REQUIRE(actions[0].children[0].children.size() >= 3);
  REQUIRE(actions[0].children[0].children[0].flags & ActionFlags::SetMarker);
  const ActionDescription &draw = actions[0].children[0].children[1];
  REQUIRE(draw.flags & ActionFlags::Drawcall);
  REQUIRE(draw.flags & ActionFlags::Indexed);
  ResourceId output = draw.outputs[0];
  REQUIRE(output != ResourceId());
  controller->SetFrameEvent(draw.eventId, true);
  const PipeState &state = controller->GetPipelineState();
  REQUIRE(state.IsCaptureLoaded()); REQUIRE(state.GetOutputTargets().size() == 1);
  REQUIRE(state.GetOutputTargets()[0].resource == output);
  REQUIRE(state.GetIBuffer().resourceId != ResourceId());
  REQUIRE(state.GetReadOnlyResources(ShaderStage::Pixel).size() == 1);
  MetalPipe::State metal = controller->GetMetalPipelineState();
  REQUIRE(metal.valid); REQUIRE(metal.eventId == draw.eventId);
  REQUIRE(metal.count == 6); REQUIRE(metal.indexed);
  REQUIRE(metal.vertex.entryPoint == "vsMain"); REQUIRE(metal.fragment.entryPoint == "fsMain");
  REQUIRE(metal.rasterizer.viewport.width == 64.0f); REQUIRE(metal.rasterizer.scissor.width == 64);
  REQUIRE(metal.depthStencil.depthCompare == CompareFunction::Less); REQUIRE(metal.depthStencil.depthWrite);
  REQUIRE(metal.fragment.textures.size() == 1); REQUIRE(metal.fragment.samplers.size() == 1);
  REQUIRE(metal.blends[0].sourceRGB == "MTLBlendFactorSourceAlpha");
  controller->SetFrameEvent(1, true); REQUIRE_FALSE(controller->GetMetalPipelineState().valid);
  controller->SetFrameEvent(draw.eventId, true);
  bytebuf data = controller->GetTextureData(output, Subresource());
  REQUIRE(data.size() == 64 * 64 * 4);
  for(size_t y = 1; y < 63; y++)
    for(size_t x = 1; x < 63; x++)
    {
      const byte *p = data.data() + (y * 64 + x) * 4;
      REQUIRE(p[0] == 8); REQUIRE(p[1] == 32); REQUIRE(p[2] == 64); REQUIRE(p[3] == 255);
    }
  if(samples > 1)
  {
    controller->SetFrameEvent(actions.back().eventId, true);
    data = controller->GetTextureData(output, Subresource()); REQUIRE(data.size() == 64*64*4);
    REQUIRE(data[(32*64+16)*4] == 12); REQUIRE(data[(32*64+48)*4] == 8);
    controller->SetFrameEvent(draw.eventId, true);
    data = controller->GetTextureData(output, Subresource()); REQUIRE(data[(32*64+16)*4] == 8);
  }
  controller->Shutdown(); file->Shutdown();
  pool->release();
}

TEST_CASE("Metal export remaps BGRA and packed HDR without changing rows", "[metal][gpu][.integration]")
{
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *native = MTL::CreateSystemDefaultDevice(); REQUIRE(native != NULL);
  auto device = new WrappedMTLDevice(native, ResourceIDGen::GetNewUniqueID());
  auto replay = device->GetReplay();
  byte bgra[] = {8,80,200,255, 16,40,150,255, 240,10,20,255, 11,220,55,255};
  Vec3f values[] = {Vec3f(0.25f,0.5f,0.75f), Vec3f(0.75f,0.25f,0.5f), Vec3f(1.0f,0.0f,0.125f), Vec3f(0.0f,1.0f,0.5f)};
  uint32_t hdr[4]; for(int i = 0; i < 4; i++) hdr[i] = ConvertToR11G11B10(values[i]);
  for(MTL::PixelFormat format : {MTL::PixelFormatBGRA8Unorm, MTL::PixelFormatBGRA8Unorm_sRGB, MTL::PixelFormatRG11B10Float})
  {
    auto desc = MTL::TextureDescriptor::alloc()->init();
    desc->setTextureType(MTL::TextureType2D); desc->setPixelFormat(format); desc->setWidth(2); desc->setHeight(2);
    desc->setStorageMode(MTL::StorageModeShared); desc->setUsage(MTL::TextureUsageShaderRead);
    RDMTL::TextureDescriptor rd(desc); desc->release();
    auto texture = device->newTextureWithDescriptor(rd); REQUIRE(texture != NULL);
    ((MTL::Texture *)texture)->replaceRegion(MTL::Region(0,0,2,2), 0, format == MTL::PixelFormatRG11B10Float ? (void *)hdr : (void *)bgra, 8);
    GetTextureDataParams params; params.forDiskSave = true; params.remap = RemapTexture::RGBA8;
    bytebuf data; replay->GetTextureData(GetResID(texture), Subresource(), params, data); REQUIRE(data.size() == 16);
    bool packed = format == MTL::PixelFormatRG11B10Float;
    REQUIRE(abs(int(data[0]) - (packed ? 64 : 200)) <= 1);
    REQUIRE(abs(int(data[1]) - (packed ? 128 : 80)) <= 1);
    REQUIRE(abs(int(data[2]) - (packed ? 191 : 8)) <= 1);
    REQUIRE(abs(int(data[8]) - (packed ? 255 : 20)) <= 1);
    params.remap = RemapTexture::RGBA32;
    replay->GetTextureData(GetResID(texture), Subresource(), params, data); REQUIRE(data.size() == 64);
    float pixel[4]; memcpy(pixel, data.data(), 16);
    float expected = packed ? 0.25f : (format == MTL::PixelFormatBGRA8Unorm_sRGB ? ConvertFromSRGB8(200) : 200.0f/255.0f);
    REQUIRE(fabs(pixel[0] - expected) < 0.001f);
    replay->PickPixel(GetResID(texture), 0, 0, Subresource(), CompType::Typeless, pixel);
    REQUIRE(fabs(pixel[0] - expected) < 0.005f);
    uint64_t window = replay->MakeOutputWindow(CreateHeadlessWindowingData(2,2), false); REQUIRE(window);
    replay->BindOutputWindow(window, false);
    TextureDisplay display; display.resourceId = GetResID(texture); display.scale = 1; display.linearDisplayAsGamma = false;
    REQUIRE(replay->RenderTexture(display)); replay->FlipOutputWindow(window);
    bytebuf normal; replay->GetOutputWindowData(window, normal); REQUIRE(normal.size() == 12);
    REQUIRE((packed ? normal[0] < normal[6] : normal[0] > normal[6]));
    display.flipY = true;
    REQUIRE(replay->RenderTexture(display)); replay->FlipOutputWindow(window);
    bytebuf flipped; replay->GetOutputWindowData(window, flipped); REQUIRE(flipped.size() == 12);
    for(size_t x = 0; x < 6; x++) { REQUIRE(flipped[x] == normal[x+6]); REQUIRE(flipped[x+6] == normal[x]); }
    replay->DestroyOutputWindow(window);
  }
  replay->Shutdown(); pool->release();
}
TEST_CASE("Metal partial replay includes CPU uploads before the original submit", "[metal][gpu][.integration]")
{
  const bool explicitModify = GENERATE(false, true);
  auto pool = NS::AutoreleasePool::alloc()->init();
  auto native = MTL::CreateSystemDefaultDevice(); REQUIRE(native);
  auto capture = new WrappedMTLDevice(native, ResourceIDGen::GetNewUniqueID(), false);
  auto device = (MTL::Device *)capture;
  NS::Error *error = NULL;
  auto library = device->newLibrary(NS::String::string(R"metal(
#include <metal_stdlib>
using namespace metal;
vertex float4 lateVS(uint id [[vertex_id]], constant float4 &scale [[buffer(0)]]) {
  const float2 p[3] = {float2(-1,-1),float2(3,-1),float2(-1,3)};
  return float4(p[id]*scale.xy+scale.zw,0,1);
}
fragment float4 lateFS(float4 p [[position]], constant float4 &tint [[buffer(0)]]) {
  return float4(tint.rgb*float3(p.x/32.0,p.y/16.0,1),1);
}
)metal", NS::UTF8StringEncoding), NULL, &error);
  INFO((error ? error->localizedDescription()->utf8String() : "")); REQUIRE(library);
  auto vs = library->newFunction(NS::String::string("lateVS", NS::UTF8StringEncoding));
  auto fs = library->newFunction(NS::String::string("lateFS", NS::UTF8StringEncoding));
  auto pipelineDesc = MTL::RenderPipelineDescriptor::alloc()->init();
  pipelineDesc->setVertexFunction(vs); pipelineDesc->setFragmentFunction(fs);
  pipelineDesc->colorAttachments()->object(0)->setPixelFormat(MTL::PixelFormatRGBA8Unorm);
  auto pipeline = device->newRenderPipelineState(pipelineDesc, &error); REQUIRE(pipeline);
  pipelineDesc->release();
  byte zero[512] = {};
  auto uniform = device->newBuffer(zero, sizeof(zero), MTL::ResourceStorageModeShared);
  auto desc = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 32, 16, false);
  desc->setStorageMode(MTL::StorageModeShared);
  desc->setUsage((MTL::TextureUsage)(MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead));
  MTL::Texture *targets[2] = {device->newTexture(desc), device->newTexture(desc)};
  REQUIRE(targets[0]); REQUIRE(targets[1]);
  auto queue = device->newCommandQueue(); REQUIRE(queue);
  rdcstr prefix = getenv("RENDERDOC_METAL_TEST_CAPTURE") ? getenv("RENDERDOC_METAL_TEST_CAPTURE") : "/tmp/metal-late-upload";
  RenderDoc::Inst().SetCaptureFileTemplate(prefix + "-late-upload");
  capture->StartFrameCapture(DeviceOwnedWindow(capture, NULL));
  // An unrelated buffer created early but submitted late must not extend lookahead
  // beyond the inspected draw's submit and import the following draw's constants.
  auto empty = queue->commandBuffer();
  bytebuf expected[2];
  for(uint32_t pass = 0; pass < 2; pass++)
  {
    auto commands = queue->commandBuffer();
    auto passDesc = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto color = passDesc->colorAttachments()->object(0);
    color->setTexture(targets[pass]); color->setLoadAction(MTL::LoadActionClear);
    color->setStoreAction(MTL::StoreActionStore);
    auto encoder = commands->renderCommandEncoder(passDesc);
    encoder->setRenderPipelineState(pipeline);
    encoder->setVertexBuffer(uniform, 0, 0); encoder->setFragmentBuffer(uniform, 256, 0);
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
    encoder->endEncoding();
    // Like Unity's ring buffer: fill/flush after encoding, before commit.
    float scale[4] = {1,1,0,0};
    float tint[4] = {pass ? 0.125f : 0.75f,0.25f,pass ? 0.75f : 0.125f,1};
    memcpy(uniform->contents(), scale, sizeof(scale));
    memcpy((byte *)uniform->contents()+256, tint, sizeof(tint));
    if(explicitModify) uniform->didModifyRange(NS::Range(0,512));
    commands->commit(); commands->waitUntilCompleted();
    REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
    expected[pass].resize(32*16*4);
    Unwrap(GetWrapped(targets[pass]))->getBytes(expected[pass].data(),128,MTL::Region(0,0,32,16),0);
    REQUIRE(expected[pass][(8*32+16)*4+3] == 255);
    REQUIRE(expected[pass][(8*32+16)*4] > 0);
  }
  empty->commit(); empty->waitUntilCompleted();
  capture->SetLastPresentedIamge(GetResID(GetWrapped(targets[1])));
  REQUIRE(capture->EndFrameCapture(DeviceOwnedWindow(capture,NULL)));
  auto file = RENDERDOC_OpenCaptureFile();
  REQUIRE(file->OpenFile(RenderDoc::Inst().GetCaptures().back().path,"",NULL).OK());
  auto opened = file->OpenCapture(ReplayOptions(),NULL); INFO(opened.first.Message().c_str());
  REQUIRE(opened.first.OK()); auto controller = opened.second;
  rdcarray<ActionDescription> draws;
  for(const auto &action : controller->GetRootActions())
    if(action.flags & ActionFlags::Drawcall) draws.push_back(action);
  REQUIRE(draws.size() == 2);
  for(uint32_t pass : {0U,1U,0U,1U})
  {
    controller->SetFrameEvent(draws[pass].eventId,true);
    auto actual = controller->GetTextureData(GetResID(GetWrapped(targets[pass])),Subresource());
    REQUIRE(actual == expected[pass]);
    auto data = controller->GetBufferData(GetResID(GetWrapped(uniform)),256,16);
    REQUIRE(data.size() == 16);
    float tint[4]; memcpy(tint,data.data(),16);
    REQUIRE(tint[0] == Approx(pass ? 0.125f : 0.75f));
    REQUIRE(tint[2] == Approx(pass ? 0.75f : 0.125f));
  }
  controller->Shutdown(); file->Shutdown(); pool->release();
}

#endif
