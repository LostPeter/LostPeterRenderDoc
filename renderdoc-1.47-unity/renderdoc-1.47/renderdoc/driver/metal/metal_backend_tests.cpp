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

#include "metal_heap.h"
#include "metal_texture.h"
#include "metal_command_queue.h"
#include "metal_buffer.h"
#include "metal_device.h"
#include "metal_function.h"
#include "metal_library.h"
#include "metal_manager.h"

#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"

// These tests require a real Metal device; run explicitly with test unit '[metal]'.
// They exercise the production chunk serializers and initial-state paths, without Xcode capture.
TEST_CASE("Metal buffer initial contents survive serialization and repeated GPU restore",
          "[metal][gpu][.integration]")
{
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *real = MTL::CreateSystemDefaultDevice();
  REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());
  real->retain();
  WrappedMTLDevice *replay = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());
  capture->GetStateRef() = CaptureState::BackgroundCapturing;
  capture->GetResourceManager()->AddResourceRecord(capture);
  MTL::CommandQueue *queue = real->newCommandQueue();
  REQUIRE(queue != NULL);

  bytebuf expected;
  expected.resize(4096);
  for(size_t i = 0; i < expected.size(); i++)
    expected[i] = byte((i * 37 + 19) ^ (i >> 3));
  MTL::Buffer *seed = real->newBuffer(expected.data(), expected.size(), MTL::ResourceStorageModeShared);
  MTL::Buffer *readback = real->newBuffer(expected.size(), MTL::ResourceStorageModeShared);
  REQUIRE(seed != NULL);
  REQUIRE(readback != NULL);

  for(MTL::ResourceOptions options : {MTL::ResourceStorageModeShared, MTL::ResourceStorageModePrivate})
  {
    INFO("storage options " << uint64_t(options));
    WrappedMTLBuffer *source =
        GetWrapped(((MTL::Device *)capture)->newBuffer(expected.size(), options));
    REQUIRE(source != NULL);
    MTL::Buffer *original = Unwrap(source);
    ResourceId id = GetResID(source);
    MetalResourceRecord *record = GetRecord(source);
    REQUIRE(record != NULL);
    StreamWriter creation(1024);
    {
      WriteSerialiser ser(&creation, Ownership::Nothing);
      record->GetLastChunk()->Write(ser);
      REQUIRE_FALSE(ser.IsErrored());
    }
    {
      ReadSerialiser ser(new StreamReader(creation.GetData(), creation.GetOffset()), Ownership::Stream);
      ser.SetUserData(replay->GetResourceManager());
      REQUIRE(ser.ReadChunk<MetalChunk>() == MetalChunk::MTLDevice_newBufferWithLength);
      REQUIRE(replay->Serialise_newBufferWithBytes(ser, NULL, NULL, 0,
                                                  MTL::ResourceStorageModeShared));
      ser.EndChunk();
      REQUIRE_FALSE(ser.IsErrored());
    }
    REQUIRE(replay->GetResourceManager()->HasResource(id));
    WrappedMTLBuffer *destination = (WrappedMTLBuffer *)replay->GetResourceManager()->GetResource(id);
    MTL::Buffer *restored = Unwrap(destination);
    REQUIRE(restored != NULL);
    REQUIRE(uint32_t(restored->storageMode()) == uint32_t(original->storageMode()));

    MTL::CommandBuffer *commands = queue->commandBuffer();
    MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
    if(original->storageMode() == MTL::StorageModeShared)
      blit->fillBuffer(original, NS::Range::Make(0, expected.size()), 0);
    else
      blit->copyFromBuffer(seed, 0, original, 0, expected.size());
    blit->endEncoding();
    commands->commit();
    commands->waitUntilCompleted();
    REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
    if(original->storageMode() == MTL::StorageModeShared)
      memcpy(source->contents(), expected.data(), expected.size());
    REQUIRE(capture->Prepare_InitialState(source));
    MetalInitialContents saved = capture->GetResourceManager()->GetInitialContents(id);
    REQUIRE(saved.resourceContents == expected);

    StreamWriter bytes(1024);
    {
      WriteSerialiser ser(&bytes, Ownership::Nothing);
      SCOPED_SERIALISE_CHUNK(SystemChunk::InitialContents);
      REQUIRE(capture->Serialise_InitialState(ser, id, record, &saved));
      REQUIRE_FALSE(ser.IsErrored());
    }
    {
      ReadSerialiser ser(new StreamReader(bytes.GetData(), bytes.GetOffset()), Ownership::Stream);
      ser.SetUserData(replay->GetResourceManager());
      REQUIRE(ser.ReadChunk<SystemChunk>() == SystemChunk::InitialContents);
      REQUIRE(replay->Serialise_InitialState(ser, ResourceId(), NULL, NULL));
      ser.EndChunk();
      REQUIRE_FALSE(ser.IsErrored());
    }
    MetalInitialContents loaded = replay->GetResourceManager()->GetInitialContents(id);
    REQUIRE(loaded.resourceContents == expected);

    for(int pass = 0; pass < 3; pass++)
    {
      commands = queue->commandBuffer();
      blit = commands->blitCommandEncoder();
      blit->fillBuffer(restored, NS::Range::Make(0, expected.size()), byte(0xA0 + pass));
      blit->copyFromBuffer(restored, 0, readback, 0, expected.size());
      blit->endEncoding();
      commands->commit();
      commands->waitUntilCompleted();
      REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
      REQUIRE(memcmp(readback->contents(), expected.data(), expected.size()) != 0);

      replay->Apply_InitialState(destination, loaded);
      commands = queue->commandBuffer();
      blit = commands->blitCommandEncoder();
      blit->copyFromBuffer(restored, 0, readback, 0, expected.size());
      blit->endEncoding();
      commands->commit();
      commands->waitUntilCompleted();
      REQUIRE(uint32_t(commands->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
      REQUIRE(memcmp(readback->contents(), expected.data(), expected.size()) == 0);
    }
    replay->Create_InitialState(id, destination, false);
    MetalInitialContents zeroed = replay->GetResourceManager()->GetInitialContents(id);
    REQUIRE(zeroed.resourceContents.size() == expected.size());
    bytebuf zeroes;
    zeroes.resize(expected.size());
    memset(zeroes.data(), 0, zeroes.size());
    REQUIRE(zeroed.resourceContents == zeroes);
    original->release();
    restored->release();
  }
  readback->release();
  seed->release();
  queue->release();
  pool->release();
}

TEST_CASE("Metal binary library and function replay from serialized bytes",
          "[metal][gpu][.integration]")
{
  const char *path = getenv("RENDERDOC_METAL_TEST_LIBRARY");
  REQUIRE(path != NULL);
  bytebuf binary;
  REQUIRE(FileIO::ReadAll(path, binary));
  REQUIRE(binary.size() > 1);
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *real = MTL::CreateSystemDefaultDevice();
  REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());
  real->retain();
  WrappedMTLDevice *replay = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());

  capture->GetStateRef() = CaptureState::BackgroundCapturing;
  capture->GetResourceManager()->AddResourceRecord(capture);

  // Split the actual metallib into discontiguous regions to exercise dispatch_data mapping.
  size_t split = binary.size() / 2;
  dispatch_data_t first = dispatch_data_create(binary.data(), split, NULL,
                                               DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  dispatch_data_t second = dispatch_data_create(binary.data() + split, binary.size() - split, NULL,
                                                DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  dispatch_data_t data = dispatch_data_create_concat(first, second);
  dispatch_release(first);
  dispatch_release(second);
  NS::Error *error = NULL;
  // Go through the Objective-C bridge, as the application's metal-cpp calls do.
  WrappedMTLLibrary *source = GetWrapped(((MTL::Device *)capture)->newLibrary(data, &error));
  INFO((error ? error->localizedDescription()->utf8String() : "library loaded"));
  REQUIRE(source != NULL);
  REQUIRE(GetRecord(source) != NULL);
  REQUIRE(GetRecord(source)->NumChunks() == 1);
  ResourceId libraryID = GetResID(source);
  StreamWriter bytes(1024);
  {
    WriteSerialiser ser(&bytes, Ownership::Nothing);
    ser.SetUserData(capture->GetResourceManager());
    GetRecord(source)->GetLastChunk()->Write(ser);
    REQUIRE_FALSE(ser.IsErrored());
  }
  dispatch_release(data);
  binary.clear();
  {
    ReadSerialiser ser(new StreamReader(bytes.GetData(), bytes.GetOffset()), Ownership::Stream);
    ser.SetUserData(replay->GetResourceManager());
    REQUIRE(ser.ReadChunk<MetalChunk>() == MetalChunk::MTLDevice_newLibraryWithData);
    REQUIRE(replay->Serialise_newLibraryWithData(ser, NULL, NULL, NULL));
    ser.EndChunk();
    REQUIRE_FALSE(ser.IsErrored());
  }
  REQUIRE(replay->GetResourceManager()->HasResource(libraryID));
  WrappedMTLLibrary *loaded = (WrappedMTLLibrary *)replay->GetResourceManager()->GetResource(libraryID);
  NS::Array *names = Unwrap(source)->functionNames();
  REQUIRE(names->count() > 0);
  REQUIRE(Unwrap(loaded)->functionNames()->count() == names->count());
  for(NS::UInteger i = 0; i < names->count(); i++)
  {
    NS::String *name = names->object<NS::String>(i);
    WrappedMTLFunction *function = GetWrapped(((MTL::Library *)source)->newFunction(name));
    REQUIRE(function != NULL);
    ResourceId functionID = GetResID(function);
    StreamWriter functionBytes(1024);
    {
      WriteSerialiser ser(&functionBytes, Ownership::Nothing);
      ser.SetUserData(capture->GetResourceManager());
      REQUIRE(GetRecord(function) != NULL);
      GetRecord(function)->GetLastChunk()->Write(ser);
    }
    {
      ReadSerialiser ser(new StreamReader(functionBytes.GetData(), functionBytes.GetOffset()),
                         Ownership::Stream);
      ser.SetUserData(replay->GetResourceManager());
      REQUIRE(ser.ReadChunk<MetalChunk>() == MetalChunk::MTLLibrary_newFunctionWithName);
      REQUIRE(loaded->Serialise_newFunctionWithName(ser, NULL, NULL));
      ser.EndChunk();
      REQUIRE_FALSE(ser.IsErrored());
    }
    REQUIRE(replay->GetResourceManager()->HasResource(functionID));
    WrappedMTLFunction *rebuilt =
        (WrappedMTLFunction *)replay->GetResourceManager()->GetResource(functionID);
    REQUIRE(uint32_t(Unwrap(rebuilt)->functionType()) == uint32_t(Unwrap(function)->functionType()));
    Unwrap(rebuilt)->release();
    Unwrap(function)->release();
  }
  Unwrap(loaded)->release();
  Unwrap(source)->release();
  pool->release();
}

TEST_CASE("Metal heap resources preserve allocation, creation dependencies and initial data", "[metal][gpu][.integration]")
{
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MTL::Device *real = MTL::CreateSystemDefaultDevice(); REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  real->retain();
  WrappedMTLDevice *replay = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());
  MTL::CommandQueue *queue = real->newCommandQueue(); REQUIRE(queue != NULL);
  auto rebuild = [&](WrappedMTLObject *source) {
    REQUIRE(GetRecord(source) != NULL);
    StreamWriter data(1024);
    { WriteSerialiser ser(&data, Ownership::Nothing); GetRecord(source)->GetLastChunk()->Write(ser); }
    ReadSerialiser ser(new StreamReader(data.GetData(), data.GetOffset()), Ownership::Stream);
    ser.SetUserData(replay->GetResourceManager()); ser.SetVersion(MetalInitParams::CurrentVersion);
    MetalChunk chunk = ser.ReadChunk<MetalChunk>();
    REQUIRE(replay->ReplayChunk(ser, chunk)); ser.EndChunk(); REQUIRE_FALSE(ser.IsErrored());
  };
  WrappedMTLCommandQueue *limited = capture->newCommandQueueWithMaxCommandBufferCount(8);
  REQUIRE(limited != NULL); rebuild(limited);
  REQUIRE(replay->GetResourceManager()->HasResource(GetResID(limited)));
  for(MTL::HeapType type : {MTL::HeapTypeAutomatic, MTL::HeapTypePlacement})
  {
    MTL::TextureDescriptor *td = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, 8, 8, false);
    td->retain(); // texture2DDescriptor returns an autoreleased descriptor
    td->setStorageMode(MTL::StorageModePrivate); td->setUsage(MTL::TextureUsageShaderRead);
    MTL::ResourceOptions options = (MTL::ResourceOptions)(MTL::ResourceStorageModePrivate | MTL::ResourceHazardTrackingModeTracked);
    MTL::SizeAndAlign ba = real->heapBufferSizeAndAlign(4096, options);
    MTL::SizeAndAlign ta = real->heapTextureSizeAndAlign(td);
    uint64_t texOffset = AlignUp(uint64_t(ba.size), uint64_t(ta.align));
    MTL::HeapDescriptor *hd = MTL::HeapDescriptor::alloc()->init();
    hd->setResourceOptions(options); hd->setType(type); hd->setSize(texOffset + ta.size + ba.align + ta.align);
    WrappedMTLHeap *heap = capture->newHeapWithDescriptor(hd); REQUIRE(heap != NULL); hd->release();
    bool placement = type == MTL::HeapTypePlacement;
    WrappedMTLBuffer *buffer = capture->NewHeapBuffer(heap, 4096, options, placement, 0); REQUIRE(buffer != NULL);
    RDMTL::TextureDescriptor desc(td);
    WrappedMTLTexture *texture = capture->NewHeapTexture(heap, desc, placement, texOffset); REQUIRE(texture != NULL);
    td->release();
    REQUIRE(((MTL::Buffer *)buffer)->heap() == (MTL::Heap *)heap);
    REQUIRE(((MTL::Texture *)texture)->heap() == (MTL::Heap *)heap);
    rebuild(heap); rebuild(buffer); rebuild(texture);
    WrappedMTLHeap *rh = (WrappedMTLHeap *)replay->GetResourceManager()->GetResource(GetResID(heap));
    WrappedMTLBuffer *rb = (WrappedMTLBuffer *)replay->GetResourceManager()->GetResource(GetResID(buffer));
    WrappedMTLTexture *rt = (WrappedMTLTexture *)replay->GetResourceManager()->GetResource(GetResID(texture));
    REQUIRE(Unwrap(rb)->heap() == Unwrap(rh)); REQUIRE(Unwrap(rt)->heap() == Unwrap(rh));
    REQUIRE(uint32_t(Unwrap(rh)->type()) == uint32_t(type));
    if(placement) { REQUIRE(Unwrap(rb)->heapOffset() == 0); REQUIRE(Unwrap(rt)->heapOffset() == texOffset); }
    bytebuf expected; expected.resize(4096);
    for(size_t i = 0; i < expected.size(); i++) expected[i] = byte((i * 17 + 53) ^ (i >> 4));
    MTL::Buffer *upload = real->newBuffer(expected.data(), expected.size(), MTL::ResourceStorageModeShared);
    REQUIRE(upload != NULL);
    MTL::CommandBuffer *cmd = queue->commandBuffer(); MTL::BlitCommandEncoder *blit = cmd->blitCommandEncoder();
    blit->copyFromBuffer(upload, 0, Unwrap(buffer), 0, 4096);
    blit->copyFromBuffer(upload, 0, 256, 2048, MTL::Size(8, 8, 1), Unwrap(texture), 0, 0, MTL::Origin(0, 0, 0));
    blit->endEncoding(); cmd->commit(); cmd->waitUntilCompleted();
    REQUIRE(uint32_t(cmd->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
    REQUIRE(capture->Prepare_InitialState(buffer)); REQUIRE(capture->Prepare_InitialState(texture));
    MetalInitialContents bi = capture->GetResourceManager()->GetInitialContents(GetResID(buffer));
    MetalInitialContents ti = capture->GetResourceManager()->GetInitialContents(GetResID(texture));
    REQUIRE(bi.resourceContents == expected);
    for(int pass = 0; pass < 2; pass++)
    {
      replay->Apply_InitialState(rb, bi); replay->Apply_InitialState(rt, ti);
      MetalInitialContents result; REQUIRE(ReadMetalTexture(real, queue, Unwrap(rt), result));
      REQUIRE(result.resourceContents == ti.resourceContents);
      MTL::Buffer *readback = real->newBuffer(4096, MTL::ResourceStorageModeShared); REQUIRE(readback != NULL);
      cmd = queue->commandBuffer(); blit = cmd->blitCommandEncoder();
      blit->copyFromBuffer(Unwrap(rb), 0, readback, 0, 4096);
      blit->endEncoding(); cmd->commit(); cmd->waitUntilCompleted();
      REQUIRE(uint32_t(cmd->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
      REQUIRE(memcmp(readback->contents(), expected.data(), expected.size()) == 0); readback->release();
    }
    upload->release(); Unwrap(rb)->release(); Unwrap(rt)->release(); Unwrap(rh)->release();
    Unwrap(buffer)->release(); Unwrap(texture)->release(); Unwrap(heap)->release();
  }
  queue->release(); pool->release();
}

TEST_CASE("Metal shader constants survive index range name copy and reset specialisation", "[metal][gpu][.integration]")
{
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  MetalHookFunctionConstants();
  MTL::Device *real = MTL::CreateSystemDefaultDevice(); REQUIRE(real != NULL);
  WrappedMTLDevice *capture = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID(), false);
  real->retain(); WrappedMTLDevice *replay = new WrappedMTLDevice(real, ResourceIDGen::GetNewUniqueID());
  NS::Error *error = NULL;
  NS::String *code = NS::String::string(
    "#include <metal_stdlib>\nusing namespace metal;\n"
    "constant uint scale [[function_constant(0)]];\n"
    "constant bool enabled [[function_constant(1)]];\n"
    "kernel void specialised(device uint *out [[buffer(0)]], uint i [[thread_position_in_grid]])"
    " { out[i] = i * scale + (enabled ? 17u : 3u); }", NS::UTF8StringEncoding);
  WrappedMTLLibrary *lib = capture->newLibraryWithSource(code, NULL, &error); REQUIRE(lib != NULL);
  auto rebuild = [&](WrappedMTLObject *object) {
    StreamWriter data(1024);
    { WriteSerialiser ser(&data, Ownership::Nothing); GetRecord(object)->GetLastChunk()->Write(ser); }
    ReadSerialiser ser(new StreamReader(data.GetData(), data.GetOffset()), Ownership::Stream);
    ser.SetVersion(MetalInitParams::CurrentVersion); ser.SetUserData(replay->GetResourceManager());
    MetalChunk chunk = ser.ReadChunk<MetalChunk>(); REQUIRE(replay->ReplayChunk(ser, chunk));
    ser.EndChunk(); REQUIRE_FALSE(ser.IsErrored());
  };
  rebuild(lib);
  MTL::FunctionConstantValues *values = MTL::FunctionConstantValues::alloc()->init();
  uint32_t scale = 5; bool enabled = true;
  values->setConstantValues(&scale, MTL::DataTypeUInt, NS::Range(0, 1));
  values->setConstantValue(&enabled, MTL::DataTypeBool, 1);
  MTL::FunctionConstantValues *copy = values->copy();
  values->reset(); scale = 9; enabled = false;
  values->setConstantValue(&scale, MTL::DataTypeUInt, NS::String::string("scale", NS::UTF8StringEncoding));
  values->setConstantValue(&enabled, MTL::DataTypeBool, NS::String::string("enabled", NS::UTF8StringEncoding));
  REQUIRE(MetalGetFunctionConstants(copy).size() == 2);
  REQUIRE(MetalGetFunctionConstants(values).size() == 2);
  MTL::CommandQueue *queue = real->newCommandQueue();
  for(int variant = 0; variant < 2; variant++)
  {
    WrappedMTLFunction *function = lib->newFunctionWithConstants(
        NS::String::string("specialised", NS::UTF8StringEncoding), variant ? values : copy, &error);
    REQUIRE(function != NULL); rebuild(function);
    WrappedMTLFunction *restored = (WrappedMTLFunction *)replay->GetResourceManager()->GetResource(GetResID(function));
    MTL::ComputePipelineState *pso = real->newComputePipelineState(Unwrap(restored), &error); REQUIRE(pso != NULL);
    MTL::Buffer *output = real->newBuffer(64 * 4, MTL::ResourceStorageModeShared); REQUIRE(output != NULL);
    MTL::CommandBuffer *cmd = queue->commandBuffer(); MTL::ComputeCommandEncoder *enc = cmd->computeCommandEncoder();
    enc->setComputePipelineState(pso); enc->setBuffer(output, 0, 0);
    enc->dispatchThreadgroups(MTL::Size(1, 1, 1), MTL::Size(64, 1, 1)); enc->endEncoding();
    cmd->commit(); cmd->waitUntilCompleted();
    REQUIRE(uint32_t(cmd->status()) == uint32_t(MTL::CommandBufferStatusCompleted));
    for(uint32_t i = 0; i < 64; i++) REQUIRE(((uint32_t *)output->contents())[i] == i * (variant ? 9 : 5) + (variant ? 3 : 17));
    output->release(); pso->release(); Unwrap(restored)->release(); Unwrap(function)->release();
  }
  values->release(); copy->release(); queue->release(); pool->release();
}
#endif
