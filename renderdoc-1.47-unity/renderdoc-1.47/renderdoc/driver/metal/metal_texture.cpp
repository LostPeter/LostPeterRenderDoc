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

#include "metal_texture.h"
#include "metal_device.h"

WrappedMTLTexture::WrappedMTLTexture(MTL::Texture *realMTLTexture, ResourceId objId,
                                     WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLTexture, objId, wrappedMTLDevice, wrappedMTLDevice->GetStateRef())
{
  if(realMTLTexture && objId != ResourceId()) AllocateObjCBridge(this);
}


bool MetalTextureLayout(MTL::Texture *texture, MetalInitialContents &initial)
{
  if(!texture || texture->sampleCount() != 1 || texture->storageMode() == MTL::StorageModeMemoryless)
    return false;
  MTL::PixelFormat format = texture->pixelFormat();
  if(format == MTL::PixelFormatDepth24Unorm_Stencil8) return false;
  uint32_t planes = format == MTL::PixelFormatDepth32Float_Stencil8 ? 2 : 1;
  initial.type = eResTexture;
  initial.textureSubresources.clear();
  uint64_t total = 0;
  uint32_t slices = (uint32_t)texture->arrayLength();
  if(texture->textureType() == MTL::TextureTypeCube || texture->textureType() == MTL::TextureTypeCubeArray)
    slices *= 6;
  for(uint32_t plane = 0; plane < planes; plane++)
  for(uint32_t slice = 0; slice < slices; slice++)
  {
    for(uint32_t mip = 0; mip < texture->mipmapLevelCount(); mip++)
    {
      MetalTextureSubresource sub;
      sub.slice = slice; sub.mip = mip;
      sub.plane = planes == 2 ? plane + 1 : 0;
      MTL::PixelFormat transferFormat = sub.plane == 1 ? MTL::PixelFormatDepth32Float :
                                       (sub.plane == 2 ? MTL::PixelFormatStencil8 : format);
      sub.width = RDCMAX(1U, (uint32_t)texture->width() >> mip);
      sub.height = RDCMAX(1U, (uint32_t)texture->height() >> mip);
      sub.depth = RDCMAX(1U, (uint32_t)texture->depth() >> mip);
      uint64_t rowBytes = GetByteSize(sub.width, 1, 1, transferFormat, 0);
      uint64_t imageBytes = GetByteSize(sub.width, sub.height, 1, transferFormat, 0);
      if(!rowBytes || imageBytes % rowBytes) return false;
      sub.rowPitch = AlignUp(rowBytes, uint64_t(256));
      sub.imagePitch = sub.rowPitch * (imageBytes / rowBytes);
      sub.offset = total;
      total += sub.imagePitch * sub.depth;
      if(total > SIZE_MAX) return false;
      initial.textureSubresources.push_back(sub);
    }
  }
  initial.resourceContents.resize((size_t)total);
  memset(initial.resourceContents.data(), 0, initial.resourceContents.size());
  return true;
}

bool ReadMetalTexture(MTL::Device *device, MTL::CommandQueue *queue, MTL::Texture *texture,
                      MetalInitialContents &initial)
{
  ScopedMetalAutoreleasePool pool;
  if(!MetalTextureLayout(texture, initial)) return false;
  MTL::Buffer *readback = device->newBuffer(initial.resourceContents.size(), MTL::ResourceStorageModeShared);
  if(!readback) return false;
  memset(readback->contents(), 0, initial.resourceContents.size());
  MTL::CommandBuffer *commands = queue->commandBuffer();
  MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
  for(const MetalTextureSubresource &sub : initial.textureSubresources)
    blit->copyFromTexture(texture, sub.slice, sub.mip, MTL::Origin(0, 0, 0),
        MTL::Size(sub.width, sub.height, sub.depth), readback, sub.offset, sub.rowPitch, sub.imagePitch,
        sub.plane == 1 ? MTL::BlitOptionDepthFromDepthStencil :
        (sub.plane == 2 ? MTL::BlitOptionStencilFromDepthStencil : MTL::BlitOptionNone));
  blit->endEncoding();
  commands->commit(); commands->waitUntilCompleted();
  bool success = commands->status() == MTL::CommandBufferStatusCompleted;
  if(success) memcpy(initial.resourceContents.data(), readback->contents(), initial.resourceContents.size());
  readback->release();
  return success;
}

bool ApplyMetalTexture(MTL::Device *device, MTL::CommandQueue *queue, MTL::Texture *texture,
                       const MetalInitialContents &initial)
{
  ScopedMetalAutoreleasePool pool;
  MetalInitialContents expected;
  if(!MetalTextureLayout(texture, expected) || expected.resourceContents.size() != initial.resourceContents.size() ||
     expected.textureSubresources.size() != initial.textureSubresources.size()) return false;
  for(size_t i = 0; i < expected.textureSubresources.size(); i++)
  {
    const MetalTextureSubresource &a = expected.textureSubresources[i], &b = initial.textureSubresources[i];
    if(a.mip != b.mip || a.slice != b.slice || a.width != b.width || a.height != b.height ||
       a.depth != b.depth || a.plane != b.plane || a.offset != b.offset || a.rowPitch != b.rowPitch || a.imagePitch != b.imagePitch)
      return false;
  }
  MTL::Buffer *upload = device->newBuffer(initial.resourceContents.data(), initial.resourceContents.size(),
                                         MTL::ResourceStorageModeShared);
  if(!upload) return false;
  MTL::CommandBuffer *commands = queue->commandBuffer();
  MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
  for(const MetalTextureSubresource &sub : initial.textureSubresources)
    blit->copyFromBuffer(upload, sub.offset, sub.rowPitch, sub.imagePitch,
        MTL::Size(sub.width, sub.height, sub.depth), texture, sub.slice, sub.mip, MTL::Origin(0, 0, 0),
        sub.plane == 1 ? MTL::BlitOptionDepthFromDepthStencil :
        (sub.plane == 2 ? MTL::BlitOptionStencilFromDepthStencil : MTL::BlitOptionNone));
  blit->endEncoding();
  commands->commit(); commands->waitUntilCompleted();
  bool success = commands->status() == MTL::CommandBufferStatusCompleted;
  upload->release();
  return success;
}

template <typename SerialiserType>
bool WrappedMTLTexture::Serialise_replaceRegion(SerialiserType &ser, MTL::Region region,
    NS::UInteger level, NS::UInteger slice, const void *bytes, NS::UInteger rowPitch,
    NS::UInteger imagePitch)
{
  SERIALISE_ELEMENT_LOCAL(Texture, this);
  SERIALISE_ELEMENT(region);
  SERIALISE_ELEMENT(level);
  SERIALISE_ELEMENT(slice);
  SERIALISE_ELEMENT(rowPitch);
  SERIALISE_ELEMENT(imagePitch);
  bytebuf data;
  if(ser.IsWriting())
  {
    // Copy only texel bytes, not undefined row padding or bytes beyond the last row.
    MTL::Texture *texture = Unwrap(this);
    uint64_t rowBytes = GetByteSize((uint32_t)region.size.width, 1, 1, texture->pixelFormat(), 0);
    uint64_t imageBytes = GetByteSize((uint32_t)region.size.width, (uint32_t)region.size.height, 1,
                                     texture->pixelFormat(), 0);
    if(!rowBytes || imageBytes % rowBytes) return false;
    uint64_t rows = imageBytes / rowBytes;
    uint64_t pitch = imagePitch ? imagePitch : rowPitch * rows;
    data.resize((size_t)(imageBytes * region.size.depth));
    for(uint64_t z = 0; z < region.size.depth; z++)
      for(uint64_t y = 0; y < rows; y++)
        memcpy(data.data() + z * imageBytes + y * rowBytes, (const byte *)bytes + z * pitch + y * rowPitch, rowBytes);
    rowPitch = rowBytes; imagePitch = imageBytes;
  }
  SERIALISE_ELEMENT(data);
  // Packed pitches are stored separately from the application's layout above.
  SERIALISE_ELEMENT_LOCAL(packedRowPitch, rowPitch);
  SERIALISE_ELEMENT_LOCAL(packedImagePitch, imagePitch);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    MTL::Texture *real = Unwrap(Texture);
    uint64_t rowBytes = GetByteSize((uint32_t)region.size.width, 1, 1, real->pixelFormat(), 0);
    uint64_t imageBytes = GetByteSize((uint32_t)region.size.width, (uint32_t)region.size.height, 1, real->pixelFormat(), 0);
    if(packedRowPitch != rowBytes || packedImagePitch != imageBytes ||
       data.size() != imageBytes * region.size.depth || level >= real->mipmapLevelCount()) return false;
    real->replaceRegion(region, level, slice, data.data(), packedRowPitch, packedImagePitch);
  }
  return true;
}
void WrappedMTLTexture::replaceRegion(MTL::Region region, NS::UInteger level, NS::UInteger slice,
                                    const void *bytes, NS::UInteger rowPitch, NS::UInteger imagePitch)
{
  SERIALISE_TIME_CALL(Unwrap(this)->replaceRegion(region, level, slice, bytes, rowPitch, imagePitch));
  if(IsCaptureMode(m_State))
  {
    GetResourceManager()->MarkDirtyResource(GetResID(this));
    if(IsActiveCapturing(m_State))
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLTexture_replaceRegion_slice);
      Serialise_replaceRegion(ser, region, level, slice, bytes, rowPitch, imagePitch);
      m_Device->AddFrameCaptureRecordChunk(scope.Get());
      GetResourceManager()->MarkResourceFrameReferenced(GetResID(this), eFrameRef_PartialWrite);
    }
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLTexture, void, replaceRegion, MTL::Region region,
  NS::UInteger level, NS::UInteger slice, const void *bytes, NS::UInteger rowPitch, NS::UInteger imagePitch);

static MTL::Texture *CreateMetalTextureView(MTL::Texture *parent, MTL::PixelFormat format,
    MTL::TextureType type, NS::Range levels, NS::Range slices, uint32_t swizzle, uint32_t variant)
{
  if(variant == 0) return parent->newTextureView(format);
  if(variant == 1) return parent->newTextureView(format, type, levels, slices);
  if(variant != 2) return NULL;
  MTL::TextureSwizzleChannels channels;
  for(uint32_t i = 0; i < 4; i++) if(((swizzle >> (i * 8)) & 0xff) > MTL::TextureSwizzleAlpha) return NULL;
  channels.red = (MTL::TextureSwizzle)(swizzle & 0xff);
  channels.green = (MTL::TextureSwizzle)((swizzle >> 8) & 0xff);
  channels.blue = (MTL::TextureSwizzle)((swizzle >> 16) & 0xff);
  channels.alpha = (MTL::TextureSwizzle)((swizzle >> 24) & 0xff);
  return parent->newTextureView(format, type, levels, slices, channels);
}

template <typename SerialiserType>
bool WrappedMTLTexture::Serialise_newTextureView(SerialiserType &ser, WrappedMTLTexture *view,
    MTL::PixelFormat format, MTL::TextureType type, NS::Range levels, NS::Range slices,
    uint32_t swizzle, uint32_t variant)
{
  SERIALISE_ELEMENT_LOCAL(Parent, this);
  SERIALISE_ELEMENT_LOCAL(View, GetResID(view)).TypedAs("MTLTexture"_lit);
  SERIALISE_ELEMENT(format);
  SERIALISE_ELEMENT(type);
  SERIALISE_ELEMENT(levels);
  SERIALISE_ELEMENT(slices);
  SERIALISE_ELEMENT(swizzle);
  SERIALISE_ELEMENT(variant);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!Parent) return false;
    MTL::Texture *real = CreateMetalTextureView(Unwrap(Parent), format, type, levels, slices, swizzle, variant);
    if(!real) { RDCERR("Failed to recreate Metal texture view"); return false; }
    WrappedMTLTexture *wrapped = NULL;
    GetResourceManager()->WrapResource(View, real, wrapped);
    wrapped->m_ParentTexture = Parent; wrapped->m_Heap = Parent->m_Heap;
    wrapped->RetainStorageOwner(Unwrap(Parent));
    m_Device->AddResource(View, ResourceType::Texture, "Texture View");
    m_Device->DerivedResource(Parent, View);
  }
  return true;
}
WrappedMTLTexture *WrappedMTLTexture::newTextureView(MTL::PixelFormat format, MTL::TextureType type,
    NS::Range levels, NS::Range slices, uint32_t swizzle, uint32_t variant)
{
  MTL::Texture *real = NULL;
  SERIALISE_TIME_CALL(real = CreateMetalTextureView(Unwrap(this), format, type, levels, slices, swizzle, variant));
  if(!real) return NULL;
  WrappedMTLTexture *view = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, view);
  view->m_ParentTexture = this; view->m_Heap = m_Heap;
  view->RetainStorageOwner(Unwrap(this));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    MetalChunk chunk = variant == 0 ? MetalChunk::MTLTexture_newTextureViewWithPixelFormat :
                       (variant == 1 ? MetalChunk::MTLTexture_newTextureViewWithPixelFormat_subset :
                                       MetalChunk::MTLTexture_newTextureViewWithPixelFormat_subset_swizzle);
    SCOPED_SERIALISE_CHUNK(chunk);
    Serialise_newTextureView(ser, view, format, type, levels, slices, swizzle, variant);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(view);
    record->AddChunk(scope.Get()); record->AddParent(GetRecord(this));
  }
  return view;
}
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLTexture, WrappedMTLTexture *, newTextureView,
    MTL::PixelFormat format, MTL::TextureType type, NS::Range levels, NS::Range slices,
    uint32_t swizzle, uint32_t variant);
