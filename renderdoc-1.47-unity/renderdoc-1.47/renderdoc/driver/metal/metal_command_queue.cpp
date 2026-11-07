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

#include "metal_command_queue.h"
#include "metal_command_buffer.h"
#include "metal_device.h"

WrappedMTLCommandQueue::WrappedMTLCommandQueue(MTL::CommandQueue *realMTLCommandQueue,
                                               ResourceId objId, WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLCommandQueue, objId, wrappedMTLDevice, wrappedMTLDevice->GetStateRef())
{
  if(realMTLCommandQueue && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLCommandQueue::Serialise_commandBuffer(SerialiserType &ser,
                                                     WrappedMTLCommandBuffer *buffer)
{
  SERIALISE_ELEMENT_LOCAL(CommandQueue, this);
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, GetResID(buffer)).TypedAs("MTLCommandBuffer"_lit);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading())
  {
    if(!CommandQueue) return false;
    MTL::CommandBuffer *real = Unwrap(CommandQueue)->commandBuffer();
    if(!real) return false;
    real->retain();
    WrappedMTLCommandBuffer *wrapped = NULL;
    GetResourceManager()->WrapResource(CommandBuffer, real, wrapped);
    wrapped->SetCommandQueue(CommandQueue);
    m_Device->TrackReplayTransient(wrapped);
  }
  return true;
}

WrappedMTLCommandBuffer *WrappedMTLCommandQueue::commandBuffer()
{
  m_Device->ProcessPendingDrawablePresents();
  MTL::CommandBuffer *realMTLCommandBuffer;
  SERIALISE_TIME_CALL(realMTLCommandBuffer = Unwrap(this)->commandBuffer());
  return WrapCommandBuffer(realMTLCommandBuffer, false);
}

WrappedMTLCommandBuffer *WrappedMTLCommandQueue::WrapCommandBuffer(MTL::CommandBuffer *realMTLCommandBuffer,
    bool descriptor, bool retained, uint64_t errorOptions)
{
  if(!realMTLCommandBuffer) return NULL;
  WrappedMTLCommandBuffer *wrappedMTLCommandBuffer;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), realMTLCommandBuffer,
                                                     wrappedMTLCommandBuffer);
  wrappedMTLCommandBuffer->SetCommandQueue(this);

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(descriptor ? MetalChunk::MTLCommandQueue_commandBufferWithDescriptor : MetalChunk::MTLCommandQueue_commandBuffer);
      if(descriptor) Serialise_commandBufferWithDescriptor(ser, wrappedMTLCommandBuffer, retained, errorOptions);
      else Serialise_commandBuffer(ser, wrappedMTLCommandBuffer);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord =
        GetResourceManager()->AddResourceRecord(wrappedMTLCommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->cmdInfo = new MetalCmdBufferRecordingInfo(this);
  }
  else
  {
    // TODO: implement RD MTL replay
    GetResourceManager()->AddResource(id, wrappedMTLCommandBuffer);
  }

  return wrappedMTLCommandBuffer;
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandQueue, WrappedMTLCommandBuffer *,
                                            commandBuffer);

WrappedMTLCommandBuffer *WrappedMTLCommandQueue::commandBufferWithDescriptor(MTL::CommandBufferDescriptor *descriptor)
{
  m_Device->ProcessPendingDrawablePresents();
  MTL::CommandBuffer *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->commandBuffer(descriptor));
  return WrapCommandBuffer(real, true, descriptor->retainedReferences(), descriptor->errorOptions());
}
WrappedMTLCommandBuffer *WrappedMTLCommandQueue::commandBufferWithUnretainedReferences()
{
  m_Device->ProcessPendingDrawablePresents();
  MTL::CommandBuffer *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->commandBufferWithUnretainedReferences());
  return WrapCommandBuffer(real, true, false, MTL::CommandBufferErrorOptionNone);
}

template <typename SerialiserType>
bool WrappedMTLCommandQueue::Serialise_commandBufferWithDescriptor(SerialiserType &ser,
    WrappedMTLCommandBuffer *buffer, bool retained, uint64_t errorOptions)
{
  SERIALISE_ELEMENT_LOCAL(CommandQueue, this);
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, GetResID(buffer)).TypedAs("MTLCommandBuffer"_lit);
  SERIALISE_ELEMENT(retained);
  SERIALISE_ELEMENT(errorOptions);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!CommandQueue) return false;
    MTL::CommandBufferDescriptor *desc = MTL::CommandBufferDescriptor::alloc()->init();
    desc->setRetainedReferences(retained);
    desc->setErrorOptions((MTL::CommandBufferErrorOption)errorOptions);
    MTL::CommandBuffer *real = Unwrap(CommandQueue)->commandBuffer(desc);
    desc->release();
    if(!real) return false;
    real->retain();
    WrappedMTLCommandBuffer *wrapped = NULL;
    GetResourceManager()->WrapResource(CommandBuffer, real, wrapped);
    wrapped->SetCommandQueue(CommandQueue);
    m_Device->TrackReplayTransient(wrapped);
  }
  return true;
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandQueue, bool, commandBufferWithDescriptor,
    WrappedMTLCommandBuffer *buffer, bool retained, uint64_t errorOptions);
