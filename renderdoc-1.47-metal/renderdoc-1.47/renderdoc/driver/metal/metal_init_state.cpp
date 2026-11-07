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
#include "metal_common.h"
#include "metal_device.h"
#include "metal_texture.h"

static rdcliteral NameOfType(MetalResourceType type)
{
  switch(type)
  {
    case eResBuffer: return "MTLBuffer"_lit;
    case eResTexture: return "MTLTexture"_lit;
    default: break;
  }
  return "MTLResource"_lit;
}

bool WrappedMTLDevice::Prepare_InitialState(WrappedMTLObject *res)
{
  ResourceId id = GetResourceManager()->GetID(res);

  if(!res || !res->m_Record)
    return false;
  MetalResourceType type = res->m_Record->m_Type;

  if(type == eResTexture)
  {
    MetalInitialContents initial;
    if(!ReadMetalTexture(Unwrap(this), m_mtlCommandQueue, Unwrap((WrappedMTLTexture *)res), initial))
    {
      RDCERR("Unsupported or failed Metal texture initial contents readback");
      return false;
    }
    GetResourceManager()->SetInitialContents(id, initial);
    return true;
  }
  if(type == eResBuffer)
  {
    WrappedMTLBuffer *buffer = (WrappedMTLBuffer *)res;
    MTL::Buffer *mtlBuffer = Unwrap(buffer);
    MTL::Buffer *mtlSharedBuffer = NULL;
    MTL::StorageMode storageMode = mtlBuffer->storageMode();
    size_t len = mtlBuffer->length();
    byte *data = NULL;
    if(storageMode == MTL::StorageModeShared)
    {
      // MTLStorageModeShared buffers are automatically synchronized
      data = (byte *)mtlBuffer->contents();
    }
    else if(storageMode == MTL::StorageModeManaged)
    {
      // MTLStorageModeManaged buffers need to call MTLBlitCommandEncoder::synchronizeResource
      MTL::CommandBuffer *mtlCommandBuffer = m_mtlCommandQueue->commandBuffer();
      MTL::BlitCommandEncoder *mtlBlitEncoder = mtlCommandBuffer->blitCommandEncoder();
      mtlBlitEncoder->synchronizeResource(mtlBuffer);
      mtlBlitEncoder->endEncoding();
      mtlCommandBuffer->commit();
      mtlCommandBuffer->waitUntilCompleted();
      data = (byte *)mtlBuffer->contents();
    }
    else if(storageMode == MTL::StorageModePrivate)
    {
      // TODO: postpone readback until data is required
      // TODO: batch readback for multiple resources to avoid sync per resource
      // MTLStorageModePrivate buffer need to copy into a temporary MTLStorageModeShared buffer
      mtlSharedBuffer = Unwrap(this)->newBuffer(len, MTL::ResourceStorageModeShared);
      if(!mtlSharedBuffer)
        return false;
      MTL::CommandBuffer *mtlCommandBuffer = m_mtlCommandQueue->commandBuffer();
      MTL::BlitCommandEncoder *mtlBlitEncoder = mtlCommandBuffer->blitCommandEncoder();
      mtlBlitEncoder->copyFromBuffer(mtlBuffer, 0, mtlSharedBuffer, 0, len);
      mtlBlitEncoder->endEncoding();
      mtlCommandBuffer->commit();
      mtlCommandBuffer->waitUntilCompleted();
      if(mtlCommandBuffer->status() == MTL::CommandBufferStatusError)
      {
        mtlSharedBuffer->release();
        RDCERR("Metal buffer initial contents readback failed");
        return false;
      }
      data = (byte *)mtlSharedBuffer->contents();
    }
    else
    {
      RDCERR("Unhandled buffer storage mode 0x%X", storageMode);
      return false;
    }

    if(!data && len)
    {
      if(mtlSharedBuffer)
        mtlSharedBuffer->release();
      return false;
    }

    bytebuf bufferContents(data, len);
    MetalInitialContents initialContents(type, bufferContents);
    GetResourceManager()->SetInitialContents(id, initialContents);
    if(mtlSharedBuffer)
    {
      mtlSharedBuffer->release();
    }
    if(storageMode == MTL::StorageModeShared)
    {
      // Set the base snapshot to match the initial contents
      MetalBufferInfo *bufInfo = res->m_Record->bufInfo;
      bufInfo->baseSnapshot.resize(len);
      RDCASSERTEQUAL(bufInfo->baseSnapshot.size(), len);
      memcpy(bufInfo->baseSnapshot.data(), bufferContents.data(), len);
    }
    return true;
  }
  else
  {
    RDCERR("Unhandled resource type %d", type);
  }

  return false;
}

uint64_t WrappedMTLDevice::GetSize_InitialState(ResourceId id, const MetalInitialContents &initial)
{
  uint64_t ret = 128;

  if(initial.type == eResBuffer || initial.type == eResTexture)
  {
    ret += initial.textureSubresources.size() * 128;
    ret += uint64_t(initial.resourceContents.size() + WriteSerialiser::GetChunkAlignment());
    return ret;
  }

  RDCERR("Unhandled resource type %s", ToStr(initial.type).c_str());
  return 0;
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_InitialState(SerialiserType &ser, ResourceId id,
                                              MetalResourceRecord *record,
                                              const MetalInitialContents *initial)
{
  SERIALISE_ELEMENT_LOCAL(type, initial->type);
  SERIALISE_ELEMENT(id).TypedAs(NameOfType(type)).Important();
  if(type == eResBuffer || type == eResTexture)
  {
    SERIALISE_CHECK_READ_ERRORS();

    bytebuf contents;
    if(ser.IsWriting())
    {
      ser.Serialise("Contents"_lit, initial->resourceContents);
    }
    else
    {
      ser.Serialise("Contents"_lit, contents);
    }
    SERIALISE_CHECK_READ_ERRORS();

    rdcarray<MetalTextureSubresource> subresources;
    if(type == eResTexture)
    {
      if(ser.IsWriting()) subresources = initial->textureSubresources;
      SERIALISE_ELEMENT(subresources);
      SERIALISE_CHECK_READ_ERRORS();
    }
    if(IsReplayingAndReading())
    {
      MetalInitialContents loaded(type, contents);
      loaded.textureSubresources = subresources;
      GetResourceManager()->SetInitialContents(id, loaded);
    }
    return true;
  }
  RDCERR("Unhandled resource type %d", type);
  return false;
}

void WrappedMTLDevice::Create_InitialState(ResourceId id, WrappedMTLObject *live, bool hasData)
{
  if(live && live->m_Type == eResTexture)
  {
    MetalInitialContents initial;
    if(MetalTextureLayout(Unwrap((WrappedMTLTexture *)live), initial))
      GetResourceManager()->SetInitialContents(id, initial);
    else RDCERR("Unsupported Metal texture without captured initial contents");
    return;
  }
  if(!live || live->m_Type != eResBuffer)
  {
    RDCERR("Metal initial state creation currently supports buffers only");
    return;
  }
  // hasData describes data provided by the creation chunk, not a missing initial-content chunk.
  MTL::Buffer *buffer = Unwrap((WrappedMTLBuffer *)live);
  bytebuf contents;
  contents.resize(buffer->length());
  memset(contents.data(), 0, contents.size());
  if(hasData && buffer->storageMode() == MTL::StorageModeShared)
    memcpy(contents.data(), buffer->contents(), contents.size());
  else if(hasData && !contents.empty())
  {
    MTL::Buffer *readback = Unwrap(this)->newBuffer(contents.size(), MTL::ResourceStorageModeShared);
    if(!readback) return;
    MTL::CommandBuffer *commands = m_mtlCommandQueue->commandBuffer();
    MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
    blit->copyFromBuffer(buffer, 0, readback, 0, contents.size());
    blit->endEncoding(); commands->commit(); commands->waitUntilCompleted();
    memcpy(contents.data(), readback->contents(), contents.size());
    readback->release();
  }
  GetResourceManager()->SetInitialContents(id, MetalInitialContents(eResBuffer, contents));
}

void WrappedMTLDevice::Apply_InitialState(WrappedMTLObject *live, MetalInitialContents &initial)
{
  if(live && live->m_Type == eResTexture && initial.type == eResTexture)
  {
    if(!ApplyMetalTexture(Unwrap(this), m_mtlCommandQueue, Unwrap((WrappedMTLTexture *)live), initial))
      RDCERR("Failed Metal texture initial contents restore");
    return;
  }
  if(!live || live->m_Type != eResBuffer || initial.type != eResBuffer)
  {
    RDCERR("Metal initial state restore currently supports buffers only");
    return;
  }

  MTL::Buffer *buffer = Unwrap((WrappedMTLBuffer *)live);
  if(initial.resourceContents.size() != buffer->length())
  {
    RDCERR("Metal buffer initial contents size does not match resource length");
    return;
  }
  const bytebuf &contents = initial.resourceContents;
  MTL::StorageMode mode = buffer->storageMode();
  if(mode == MTL::StorageModeShared || mode == MTL::StorageModeManaged)
  {
    if(contents.empty())
      return;
    if(!buffer->contents())
    {
      RDCERR("Metal CPU-visible buffer has no mapped contents");
      return;
    }
    memcpy(buffer->contents(), contents.data(), contents.size());
    if(mode == MTL::StorageModeManaged)
      buffer->didModifyRange(NS::Range::Make(0, contents.size()));
  }
  else if(mode == MTL::StorageModePrivate)
  {
    if(contents.empty())
      return;
    MTL::Buffer *upload = Unwrap(this)->newBuffer(contents.data(), contents.size(),
                                                MTL::ResourceStorageModeShared);
    if(!upload)
    {
      RDCERR("Cannot allocate Metal initial contents upload buffer");
      return;
    }
    MTL::CommandBuffer *commands = m_mtlCommandQueue->commandBuffer();
    MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
    blit->copyFromBuffer(upload, 0, buffer, 0, contents.size());
    blit->endEncoding();
    commands->commit();
    commands->waitUntilCompleted();
    if(commands->status() == MTL::CommandBufferStatusError)
      RDCERR("Metal buffer initial contents upload failed");
    upload->release();
  }
  else
  {
    RDCERR("Cannot restore Metal buffer storage mode 0x%X", mode);
  }
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLDevice, void, InitialState, ResourceId id,
                                MetalResourceRecord *record, const MetalInitialContents *initial);
