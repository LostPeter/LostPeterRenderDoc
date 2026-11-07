#include "metal_device.h"
#include "metal_buffer.h"
#include "metal_texture.h"
#include "metal_command_queue.h"
#include "metal_command_buffer.h"
#include "metal_blit_command_encoder.h"
#include "metal_replay.h"
#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"

TEST_CASE("Metal blit transfers retain source mip and replay all transfer data", "[metal][gpu][.integration]")
{
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *native = MTL::CreateSystemDefaultDevice(); REQUIRE(native != NULL);
  auto capture = new WrappedMTLDevice(native, ResourceIDGen::GetNewUniqueID(), false);
  MTL::Device *device = (MTL::Device *)capture;
  auto texture = [&](uint32_t width, uint32_t height, uint32_t slices, uint32_t mips) {
    auto desc = MTL::TextureDescriptor::alloc()->init();
    desc->setTextureType(slices > 1 ? MTL::TextureType2DArray : MTL::TextureType2D);
    desc->setPixelFormat(MTL::PixelFormatRGBA8Unorm); desc->setWidth(width); desc->setHeight(height);
    desc->setArrayLength(slices); desc->setMipmapLevelCount(mips); desc->setStorageMode(MTL::StorageModeShared);
    desc->setUsage((MTL::TextureUsage)(MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite));
    MTL::Texture *result = device->newTexture(desc); desc->release(); REQUIRE(result != NULL); return result;
  };
  MTL::Texture *source = texture(16, 16, 2, 2), *copied = texture(16, 16, 2, 2);
  MTL::Texture *target = texture(8, 8, 1, 1), *uploaded = texture(8, 8, 1, 1), *mipped = texture(8, 8, 1, 2);
  for(uint32_t slice = 0; slice < 2; slice++) for(uint32_t mip = 0; mip < 2; mip++)
  {
    uint32_t width = 16 >> mip; bytebuf data; data.resize(width * width * 4);
    for(size_t i = 0; i < data.size(); i += 4)
    { data[i] = byte(10 + slice * 50 + mip * 20); data[i+1] = byte(60 + mip * 10); data[i+2] = byte(140 + slice * 5); data[i+3] = 255; }
    source->replaceRegion(MTL::Region(0, 0, 0, width, width, 1), mip, slice, data.data(), width * 4, width * width * 4);
  }
  byte mipPixels[8 * 8 * 4];
  for(size_t i = 0; i < sizeof(mipPixels); i += 4)
  { mipPixels[i] = 88; mipPixels[i+1] = 44; mipPixels[i+2] = 22; mipPixels[i+3] = 255; }
  mipped->replaceRegion(MTL::Region(0, 0, 8, 8), 0, mipPixels, 32);
  bytebuf uploadData; uploadData.resize(4096);
  for(size_t i = 0; i < uploadData.size(); i++) uploadData[i] = byte(i * 7 + 13);
  for(uint32_t y = 0; y < 8; y++) for(uint32_t x = 0; x < 8; x++)
  { byte *p = uploadData.data() + 256 + y * 256 + x * 4; p[0] = 77; p[1] = 55; p[2] = 33; p[3] = 255; }
  byte zero[2048] = {};
  MTL::Buffer *upload = device->newBuffer(uploadData.data(), uploadData.size(), MTL::ResourceStorageModeShared);
  MTL::Buffer *output = device->newBuffer(zero, 256, MTL::ResourceStorageModeShared);
  MTL::Buffer *readback = device->newBuffer(zero, 2048, MTL::ResourceStorageModeShared);
  MTL::CommandQueue *queue = device->newCommandQueue(); REQUIRE(queue != NULL);
  rdcstr prefix = getenv("RENDERDOC_METAL_TEST_CAPTURE") ? getenv("RENDERDOC_METAL_TEST_CAPTURE") : "/tmp/metal-blit-test";
  RenderDoc::Inst().SetCaptureFileTemplate(prefix + "-blits");
  capture->StartFrameCapture(DeviceOwnedWindow(capture, NULL));
  MTL::CommandBuffer *commands = queue->commandBuffer(); MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
  blit->setLabel(NS::String::string("Unity transfer paths", NS::UTF8StringEncoding));
  blit->pushDebugGroup(NS::String::string("Transfers", NS::UTF8StringEncoding));
  blit->fillBuffer(output, NS::Range(128, 32), 0x5a);
  blit->copyFromBuffer(upload, 12, output, 36, 64);
  blit->copyFromBuffer(upload, 256, 256, 2048, MTL::Size(8,8,1), uploaded, 0, 0, MTL::Origin(0,0,0), MTL::BlitOptionNone);
  // Source mip differs from source slice: this detects the original bridge argument bug.
  blit->copyFromTexture(source, 0, 1, MTL::Origin(0,0,0), MTL::Size(8,8,1), target, 0, 0, MTL::Origin(0,0,0));
  blit->copyFromTexture(target, 0, 0, MTL::Origin(0,0,0), MTL::Size(8,8,1), readback, 0, 256, 2048, MTL::BlitOptionNone);
  blit->copyFromTexture(source, copied);
  blit->copyFromTexture(source, 0, 1, copied, 1, 1, 1, 1);
  blit->generateMipmaps(mipped);
  blit->popDebugGroup(); blit->endEncoding(); commands->commit(); commands->waitUntilCompleted();
  REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
  REQUIRE(((byte *)readback->contents())[0] == 30);
  capture->SetLastPresentedIamge(GetResID(GetWrapped(target)));
  REQUIRE(capture->EndFrameCapture(DeviceOwnedWindow(capture, NULL)));
  ICaptureFile *file = RENDERDOC_OpenCaptureFile();
  REQUIRE(file->OpenFile(RenderDoc::Inst().GetCaptures().back().path, "", NULL).OK());
  auto opened = file->OpenCapture(ReplayOptions(), NULL); INFO(opened.first.Message().c_str()); REQUIRE(opened.first.OK());
  IReplayController *controller = opened.second; REQUIRE(controller != NULL);
  rdcarray<ActionDescription> actions;
  std::function<void(const rdcarray<ActionDescription> &)> walk = [&](const rdcarray<ActionDescription> &items) {
    for(const auto &item : items) { actions.push_back(item); walk(item.children); }
  };
  walk(controller->GetRootActions()); REQUIRE(actions.size() >= 11);
  uint32_t copies = 0; for(const auto &action : actions) if(action.flags & ActionFlags::Copy) copies++;
  REQUIRE(copies == 6);
  for(int repeat = 0; repeat < 2; repeat++)
  {
    controller->SetFrameEvent(actions.back().eventId, true);
    bytebuf data = controller->GetTextureData(GetResID(GetWrapped(target)), Subresource());
    REQUIRE(data.size() == 256);
    for(size_t i = 0; i < data.size(); i += 4)
    { REQUIRE(data[i] == 30); REQUIRE(data[i+1] == 70); REQUIRE(data[i+2] == 140); REQUIRE(data[i+3] == 255); }
    Subresource sub; sub.mip = 1; sub.slice = 1;
    REQUIRE(controller->GetTextureData(GetResID(GetWrapped(copied)), sub) == data);
    bytebuf bytes = controller->GetBufferData(GetResID(GetWrapped(output)), 0, 256);
    REQUIRE(bytes.size() == 256);
    for(size_t i = 0; i < 64; i++) REQUIRE(bytes[36+i] == uploadData[12+i]);
    for(size_t i = 128; i < 160; i++) REQUIRE(bytes[i] == 0x5a);
    sub.slice = 0; data = controller->GetTextureData(GetResID(GetWrapped(mipped)), sub); REQUIRE(data.size() == 64);
    for(size_t i = 0; i < data.size(); i += 4)
    { REQUIRE(data[i] == 88); REQUIRE(data[i+1] == 44); REQUIRE(data[i+2] == 22); REQUIRE(data[i+3] == 255); }
    data = controller->GetTextureData(GetResID(GetWrapped(uploaded)), Subresource()); REQUIRE(data.size() == 256);
    for(size_t i = 0; i < data.size(); i += 4)
    { REQUIRE(data[i] == 77); REQUIRE(data[i+1] == 55); REQUIRE(data[i+2] == 33); REQUIRE(data[i+3] == 255); }
    bytes = controller->GetBufferData(GetResID(GetWrapped(readback)), 0, 2048); REQUIRE(bytes.size() == 2048);
    for(size_t y = 0; y < 8; y++) for(size_t x = 0; x < 8; x++) REQUIRE(bytes[y*256+x*4] == 30);
    controller->SetFrameEvent(actions[0].eventId, true);
  }
  controller->Shutdown(); file->Shutdown(); pool->release();
}
#endif
