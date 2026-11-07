#include "metal_replay.h"
#include "metal_device.h"
#include "metal_texture.h"
#include "maths/formatpacking.h"
#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"

TEST_CASE("Metal inspection reads distinct MSAA samples, averages, depth and stencil", "[metal][gpu][.integration]")
{
  ScopedMetalAutoreleasePool pool;
  MTL::Device *native = MTL::CreateSystemDefaultDevice(); REQUIRE(native);
  auto wrapped = new WrappedMTLDevice(native, ResourceIDGen::GetNewUniqueID());
  MetalReplay *replay = wrapped->GetReplay();
  NS::Error *error = NULL;
  const char *code = R"metal(
#include <metal_stdlib>
using namespace metal;
vertex float4 vs(uint i [[vertex_id]]) {
  float2 p[] = {float2(-1,-1),float2(3,-1),float2(-1,3)}; return float4(p[i],0.25,1);
}
struct Fragment { float4 color [[color(0)]]; float depth [[depth(any)]]; };
fragment Fragment fs(float4 p [[position]], uint s [[sample_id]]) {
 Fragment f; f.color=float4(s==0?1.0:0.0,s==1?1.0:0.0,p.y<8?0.25:0.75,1);
 f.depth=(s==0?0.25:0.5)+(p.y<8?0.0:0.25); return f;
})metal";
  MTL::Library *library = native->newLibrary(NS::String::string(code, NS::UTF8StringEncoding), NULL, &error);
  INFO((error ? error->localizedDescription()->utf8String() : "")); REQUIRE(library);
  auto vs = library->newFunction(NS::String::string("vs", NS::UTF8StringEncoding));
  auto fs = library->newFunction(NS::String::string("fs", NS::UTF8StringEncoding));
  auto queue = native->newCommandQueue();
  auto dsDesc = MTL::DepthStencilDescriptor::alloc()->init();
  dsDesc->setDepthCompareFunction(MTL::CompareFunctionAlways); dsDesc->setDepthWriteEnabled(true);
  auto stencilDesc = MTL::StencilDescriptor::alloc()->init();
  stencilDesc->setStencilCompareFunction(MTL::CompareFunctionAlways);
  stencilDesc->setDepthStencilPassOperation(MTL::StencilOperationReplace);
  dsDesc->setFrontFaceStencil(stencilDesc); dsDesc->setBackFaceStencil(stencilDesc);
  auto dsState = native->newDepthStencilState(dsDesc); dsDesc->release(); stencilDesc->release();
  for(MTL::PixelFormat format : {MTL::PixelFormatRGBA8Unorm, MTL::PixelFormatBGRA8Unorm_sRGB, MTL::PixelFormatRG11B10Float})
  {
    auto desc = MTL::TextureDescriptor::texture2DDescriptor(format, 16, 16, false);
    desc->setTextureType(MTL::TextureType2DMultisample); desc->setSampleCount(2);
    desc->setStorageMode(MTL::StorageModePrivate);
    // Exercise staging without expanding the native render-target-only allocation.
    desc->setUsage(MTL::TextureUsageRenderTarget);
    auto color = native->newTexture(desc); REQUIRE(color);
    desc->setPixelFormat(MTL::PixelFormatDepth32Float_Stencil8);
    auto depth = native->newTexture(desc); REQUIRE(depth);
    WrappedMTLTexture *colorWrapper = NULL, *depthWrapper = NULL;
    wrapped->GetResourceManager()->WrapResource(ResourceId(), color, colorWrapper);
    wrapped->GetResourceManager()->WrapResource(ResourceId(), depth, depthWrapper);
    auto pipelineDesc = MTL::RenderPipelineDescriptor::alloc()->init();
    pipelineDesc->setVertexFunction(vs); pipelineDesc->setFragmentFunction(fs); pipelineDesc->setRasterSampleCount(2);
    pipelineDesc->colorAttachments()->object(0)->setPixelFormat(format);
    pipelineDesc->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float_Stencil8);
    pipelineDesc->setStencilAttachmentPixelFormat(MTL::PixelFormatDepth32Float_Stencil8);
    auto pipeline = native->newRenderPipelineState(pipelineDesc, &error); REQUIRE(pipeline); pipelineDesc->release();
    auto pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto ca = pass->colorAttachments()->object(0); ca->setTexture(color); ca->setLoadAction(MTL::LoadActionClear); ca->setStoreAction(MTL::StoreActionStore);
    auto da = pass->depthAttachment(); da->setTexture(depth); da->setLoadAction(MTL::LoadActionClear); da->setStoreAction(MTL::StoreActionStore);
    auto sa = pass->stencilAttachment(); sa->setTexture(depth); sa->setLoadAction(MTL::LoadActionClear); sa->setStoreAction(MTL::StoreActionStore);
    auto commands = queue->commandBuffer(); auto encoder = commands->renderCommandEncoder(pass);
    encoder->setRenderPipelineState(pipeline); encoder->setDepthStencilState(dsState); encoder->setStencilReferenceValue(53);
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
    encoder->setStencilReferenceValue(117); encoder->setScissorRect(MTL::ScissorRect{0,8,16,8});
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
    encoder->endEncoding(); commands->commit(); commands->waitUntilCompleted();
    REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
    REQUIRE(replay->GetTexture(GetResID(colorWrapper)).type == TextureType::Texture2DMS);
    for(uint32_t sample : {0U, 1U, ~0U})
    {
      Subresource sub; sub.sample = sample;
      GetTextureDataParams params; params.remap = RemapTexture::RGBA32;
      bytebuf data; replay->GetTextureData(GetResID(colorWrapper), sub, params, data);
      REQUIRE(data.size() == 16*16*16);
      const float *v = (const float *)data.data();
      REQUIRE(v[0] == Approx(sample == 0 ? 1.0 : sample == 1 ? 0.0 : 0.5).margin(0.01));
      REQUIRE(v[1] == Approx(sample == 0 ? 0.0 : sample == 1 ? 1.0 : 0.5).margin(0.01));
      REQUIRE(v[2] == Approx(0.25).margin(0.01));
      REQUIRE(v[12*16*4+2] == Approx(0.75).margin(0.01));
      float pixel[4]; replay->PickPixel(GetResID(colorWrapper), 2, 2, sub, CompType::Typeless, pixel);
      REQUIRE(pixel[0] == Approx(v[0]).margin(0.01)); REQUIRE(pixel[2] == Approx(0.25).margin(0.01));
      replay->GetTextureData(GetResID(depthWrapper), sub, GetTextureDataParams(), data);
      REQUIRE(data.size() == 16*16*8); float d; memcpy(&d,data.data(),4);
      REQUIRE(d == Approx(sample == 0 ? 0.25 : sample == 1 ? 0.5 : 0.375)); REQUIRE(data[4] == 53);
      replay->PickPixel(GetResID(depthWrapper), 2, 2, sub, CompType::Typeless, pixel);
      REQUIRE(pixel[0] == Approx(d)); REQUIRE(pixel[1] == Approx(53.0/255.0));
      float low[4], high[4]; REQUIRE(replay->GetMinMax(GetResID(depthWrapper), sub, CompType::Typeless, low, high));
      REQUIRE(low[0] == Approx(d)); REQUIRE(high[0] == Approx(d+0.25));
      REQUIRE(low[1] == Approx(53.0/255.0));
      rdcfixedarray<bool,4> channels = {true,false,false,false}; rdcarray<uint32_t> histogram;
      REQUIRE(replay->GetHistogram(GetResID(depthWrapper), sub, CompType::Typeless, 0, 1, channels, histogram));
      REQUIRE(histogram.size() == 256); REQUIRE(histogram[uint32_t(d*256)] == 128); REQUIRE(histogram[uint32_t((d+0.25)*256)] == 128);
      uint64_t window = replay->MakeOutputWindow(CreateHeadlessWindowingData(16,16), false); REQUIRE(window);
      replay->BindOutputWindow(window, false);
      TextureDisplay display; display.resourceId = GetResID(colorWrapper); display.subresource = sub; display.scale = 1;
      auto verifyRows = [&](TextureDisplay cfg, uint32_t channel) {
        cfg.flipY = false;
        REQUIRE(replay->RenderTexture(cfg)); replay->FlipOutputWindow(window);
        bytebuf normal; replay->GetOutputWindowData(window, normal); REQUIRE(normal.size() == 16*16*3);
        // Native row 0 has smaller blue/depth/stencil values. The display's top row
        // must show row 0, matching PickPixel(x,0) and GetTextureData, not row 15.
        REQUIRE(normal[(2*16+2)*3+channel] < normal[(13*16+2)*3+channel]);
        cfg.flipY = true;
        REQUIRE(replay->RenderTexture(cfg)); replay->FlipOutputWindow(window);
        bytebuf flipped; replay->GetOutputWindowData(window, flipped); REQUIRE(flipped.size() == normal.size());
        REQUIRE(flipped[(2*16+2)*3+channel] > flipped[(13*16+2)*3+channel]);
      };
      verifyRows(display, 2);
      display.resourceId = GetResID(depthWrapper); display.red = true; display.green = display.blue = display.alpha = false;
      verifyRows(display, 0);
      display.red = false; display.green = true; verifyRows(display, 0);
      replay->DestroyOutputWindow(window);
    }
    pipeline->release();
  }
  dsState->release(); queue->release(); fs->release(); vs->release(); library->release(); replay->Shutdown();
}

TEST_CASE("Metal Unity draw attachments remain readable at intermediate events", "[metal][gpu][.integration]")
{
  const char *path = getenv("RENDERDOC_METAL_INSPECT_CAPTURE");
  if(!path) { SUCCEED("Set RENDERDOC_METAL_INSPECT_CAPTURE to verify a real Unity frame"); return; }
  ICaptureFile *file = RENDERDOC_OpenCaptureFile(); REQUIRE(file->OpenFile(path, "", NULL).OK());
  auto opened = file->OpenCapture(ReplayOptions(), NULL); INFO(opened.first.Message().c_str()); REQUIRE(opened.first.OK());
  auto controller = opened.second;
  rdcarray<uint32_t> events;
  std::function<void(const rdcarray<ActionDescription> &)> collect = [&](const auto &actions) {
    for(const auto &action : actions) { if(action.flags & ActionFlags::Drawcall) events.push_back(action.eventId); collect(action.children); }
  };
  collect(controller->GetRootActions()); REQUIRE(events.size() > 100);
  uint32_t checked = 0, msaa = 0;
  for(size_t i = 0; i < events.size(); i += RDCMAX(size_t(1), events.size()/16))
  {
    controller->SetFrameEvent(events[i], true);
    rdcarray<Descriptor> attachments = controller->GetPipelineState().GetOutputTargets();
    attachments.push_back(controller->GetPipelineState().GetDepthTarget());
    for(const auto &attachment : attachments)
    {
      if(attachment.resource == ResourceId()) continue;
      Subresource sub; sub.mip = attachment.firstMip; sub.slice = attachment.firstSlice;
      TextureDescription texture;
      for(const auto &item : controller->GetTextures()) if(item.resourceId == attachment.resource) texture = item;
      bytebuf data = controller->GetTextureData(attachment.resource, sub);
      INFO("EID " << events[i] << " attachment " << ToStr(attachment.resource).c_str() << " samples " << texture.msSamp);
      REQUIRE(!data.empty()); checked++;
      if(texture.msSamp > 1)
      {
        sub.sample = 1; bytebuf second = controller->GetTextureData(attachment.resource, sub); REQUIRE(second.size() == data.size());
        sub.sample = ~0U; REQUIRE(controller->GetTextureData(attachment.resource, sub).size() == data.size()); msaa++;
      }
    }
  }
  REQUIRE(msaa > 0); RDCLOG("Unity attachment inspection: %u attachments at 16 sampled draw events, %u multisample", checked, msaa);
  controller->Shutdown(); file->Shutdown();
}
#endif
