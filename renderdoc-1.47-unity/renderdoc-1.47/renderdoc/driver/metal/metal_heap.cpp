#include "metal_heap.h"
#include "metal_device.h"
#include "metal_buffer.h"
#include "metal_texture.h"

WrappedMTLHeap::WrappedMTLHeap(MTL::Heap *real, ResourceId id, WrappedMTLDevice *device)
    : WrappedMTLObject(real, id, device, device->GetStateRef())
{
  if(real && id != ResourceId()) AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newHeap(SerialiserType &ser, WrappedMTLHeap *heap,
                                        uint64_t size, uint64_t options, uint64_t type)
{
  SERIALISE_ELEMENT_LOCAL(Heap, GetResID(heap)).TypedAs("MTLHeap"_lit);
  SERIALISE_ELEMENT(size).Important();
  SERIALISE_ELEMENT(options);
  SERIALISE_ELEMENT(type);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(type != MTL::HeapTypeAutomatic && type != MTL::HeapTypePlacement)
    {
      RDCERR("Unsupported Metal heap type %llu", type);
      return false;
    }
    MTL::HeapDescriptor *desc = MTL::HeapDescriptor::alloc()->init();
    desc->setSize(size);
    desc->setResourceOptions((MTL::ResourceOptions)options);
    desc->setType((MTL::HeapType)type);
    MTL::Heap *real = Unwrap(this)->newHeap(desc);
    desc->release();
    if(!real) { RDCERR("Could not recreate Metal heap (%llu bytes)", size); return false; }
    WrappedMTLHeap *wrapped = NULL;
    GetResourceManager()->WrapResource(Heap, real, wrapped);
    AddResource(Heap, ResourceType::Memory, "Heap");
    DerivedResource(this, Heap);
  }
  return true;
}

WrappedMTLHeap *WrappedMTLDevice::newHeapWithDescriptor(MTL::HeapDescriptor *descriptor)
{
  if(descriptor->type() != MTL::HeapTypeAutomatic && descriptor->type() != MTL::HeapTypePlacement)
    RDCFATAL("Metal sparse heap capture is not implemented");
  MTL::Heap *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->newHeap(descriptor));
  if(!real) return NULL;
  WrappedMTLHeap *heap = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, heap);
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLDevice_newHeapWithDescriptor);
    Serialise_newHeap(ser, heap, descriptor->size(), descriptor->resourceOptions(), descriptor->type());
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(heap);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(this));
  }
  return heap;
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newHeapBuffer(SerialiserType &ser, WrappedMTLHeap *heap,
    WrappedMTLBuffer *buffer, uint64_t length, uint64_t options, bool placement, uint64_t offset)
{
  SERIALISE_ELEMENT(heap);
  SERIALISE_ELEMENT_LOCAL(Buffer, GetResID(buffer)).TypedAs("MTLBuffer"_lit);
  SERIALISE_ELEMENT(length).Important();
  SERIALISE_ELEMENT(options);
  SERIALISE_ELEMENT(placement);
  SERIALISE_ELEMENT(offset);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!heap) return false;
    MTL::Buffer *real = placement ? Unwrap(heap)->newBuffer(length, (MTL::ResourceOptions)options, offset)
                                : Unwrap(heap)->newBuffer(length, (MTL::ResourceOptions)options);
    if(!real) { RDCERR("Could not recreate Metal heap buffer"); return false; }
    WrappedMTLBuffer *wrapped = NULL;
    GetResourceManager()->WrapResource(Buffer, real, wrapped);
    wrapped->m_Heap = heap;
    wrapped->RetainStorageOwner(Unwrap(heap));
    AddResource(Buffer, ResourceType::Buffer, "Heap Buffer");
    DerivedResource(heap, Buffer);
  }
  return true;
}

WrappedMTLBuffer *WrappedMTLDevice::NewHeapBuffer(WrappedMTLHeap *heap, uint64_t length,
    uint64_t options, bool placement, uint64_t offset)
{
  MTL::Buffer *real = NULL;
  SERIALISE_TIME_CALL(real = placement ? Unwrap(heap)->newBuffer(length, (MTL::ResourceOptions)options, offset)
                                      : Unwrap(heap)->newBuffer(length, (MTL::ResourceOptions)options));
  if(!real) return NULL;
  WrappedMTLBuffer *buffer = NULL;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), real, buffer);
  buffer->m_Heap = heap;
  buffer->RetainStorageOwner(Unwrap(heap));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLHeap_newBuffer);
    Serialise_newHeapBuffer(ser, heap, buffer, length, options, placement, offset);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(buffer);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(heap));
    record->bufInfo = new MetalBufferInfo(real->storageMode());
    if(real->storageMode() == MTL::StorageModeShared)
    {
      record->bufInfo->data = (byte *)real->contents();
      record->bufInfo->length = real->length();
    }
    GetResourceManager()->MarkDirtyResource(id);
  }
  return buffer;
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newHeapTexture(SerialiserType &ser, WrappedMTLHeap *heap,
    WrappedMTLTexture *texture, RDMTL::TextureDescriptor &descriptor, bool placement, uint64_t offset)
{
  SERIALISE_ELEMENT(heap);
  SERIALISE_ELEMENT_LOCAL(Texture, GetResID(texture)).TypedAs("MTLTexture"_lit);
  SERIALISE_ELEMENT(descriptor);
  SERIALISE_ELEMENT(placement);
  SERIALISE_ELEMENT(offset);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!heap) return false;
    // Preserve the original usage/alignment for placement allocations. Expanding the usage
    // can change the native heap allocation size and cause an adjacent allocation to overlap.
    MTL::TextureDescriptor *desc(descriptor);
    MTL::Texture *real = placement ? Unwrap(heap)->newTexture(desc, offset) : Unwrap(heap)->newTexture(desc);
    desc->release();
    if(!real) { RDCERR("Could not recreate Metal heap texture"); return false; }
    WrappedMTLTexture *wrapped = NULL;
    GetResourceManager()->WrapResource(Texture, real, wrapped);
    wrapped->m_Heap = heap;
    wrapped->RetainStorageOwner(Unwrap(heap));
    AddResource(Texture, ResourceType::Texture, "Heap Texture");
    DerivedResource(heap, Texture);
  }
  return true;
}

WrappedMTLTexture *WrappedMTLDevice::NewHeapTexture(WrappedMTLHeap *heap,
    RDMTL::TextureDescriptor &descriptor, bool placement, uint64_t offset)
{
  MTL::TextureDescriptor *desc(descriptor);
  MTL::Texture *real = NULL;
  SERIALISE_TIME_CALL(real = placement ? Unwrap(heap)->newTexture(desc, offset) : Unwrap(heap)->newTexture(desc));
  desc->release();
  if(!real) return NULL;
  WrappedMTLTexture *texture = NULL;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), real, texture);
  texture->m_Heap = heap;
  texture->RetainStorageOwner(Unwrap(heap));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLHeap_newTexture);
    Serialise_newHeapTexture(ser, heap, texture, descriptor, placement, offset);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(texture);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(heap));
    GetResourceManager()->MarkDirtyResource(id);
  }
  return texture;
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLDevice, bool, newHeap, WrappedMTLHeap *heap,
    uint64_t size, uint64_t options, uint64_t type);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLDevice, bool, newHeapBuffer, WrappedMTLHeap *heap,
    WrappedMTLBuffer *buffer, uint64_t length, uint64_t options, bool placement, uint64_t offset);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLDevice, bool, newHeapTexture, WrappedMTLHeap *heap,
    WrappedMTLTexture *texture, RDMTL::TextureDescriptor &descriptor, bool placement, uint64_t offset);
